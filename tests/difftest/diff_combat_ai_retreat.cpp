// Diff tests of aiCheckRetreat and doSpellAI (h3/combat/ai_retreat) on the shared stand (combat_stand.h).
#include "difftest/ai_artifact_stand.h"
#include "difftest/combat_stand.h"
#include "difftest/human_stand.h"
#include "h3/combat/battle_loop.h"

using namespace combat_stand;

// The combat AI's retreat decision and spell turn (h3/combat/ai_retreat): failedSiege, getSurrenderCost,
// aiCheckRetreat (with the owner's towns and gold, the victory condition, and the image's aiGetValueOfArtifact as the
// artifact values), doSpellAI and the whole setNextArmy (h3/combat/next_army: the stack's turn begins, with Wraiths,
// Faerie Dragons, Enchanters and the artifact casts, then getControl's doSpellAI), ours against the image's; then the
// combat manager and the RNG.
TEST(Diff_CombatAi_Retreat) {
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    PathConstants pk;
    if (!LoadPathConstants(s.exe, ref::ExeFor<PathExeData>(), pk)) {
        test::Fail(__FILE__, __LINE__, "path constants");
        return;
    }
    const ref::Addr kPathfinderPtr = {0x6992d4, 0x6982fc};
    const ref::Addr kFailedSiege = {0x41e5c0, 0x41e4f0};    // thiscall (cm) -> bool
    const ref::Addr kSurrenderCost = {0x477330, 0x477990};  // thiscall (cm) -> long
    const ref::Addr kCheckRetreat = {0x41e6f0, 0x41e620};   // thiscall (cm) -> bool
    const ref::Addr kDoSpellAi = {0x422f20, 0x422e50};      // thiscall (cm) -> bool
    const ref::Addr kSetNextArmy = {0x464f10, 0x4654c0};    // thiscall cm::(side, index)
    const ref::Addr kNextArmy = {0x464c60, 0x465210};       // thiscall cm::(bool checkBadMorale) -> bool
    const ref::Addr kCheckGetAiMove = {0x477810, 0x477e70};  // thiscall cm::()
    int32_t* costVar = At<int32_t>(human_stand::hc::kSurrenderCost);
    const int32_t savedCost = *costVar;
    std::mt19937 rp(6161);  // checkGetAIMove's cases (their own stream)
    Counter getMove, dialogs;
    int humanMoves = 0, prompts[2] = {}, moveRetreats = 0, moveSurrenders = 0;
    constexpr uint32_t kCmSprites = 0x5404, kCmAutoCombat = 0x132c4;
    uint8_t* sprites[2] = {ImageNew(0x400), ImageNew(0x400)};
    const ref::Addr kAdvManager = {0x6992b8, 0x6982e0};
    uint32_t* advSlot = At<uint32_t>(kAdvManager);
    const uint32_t savedAdv = *advSlot;
    *advSlot = uint32_t(uintptr_t(ImageNew(0x400)));
    constexpr uint32_t kVictory = 0x1f89c, kPlayers = 0x20ad0, kPlayerSize = 0x168, kTowns = 0x21614;
    constexpr int kTownCount = 6;
    // The game's victory condition, players and towns pointer are set per case: restored at the end.
    std::vector<uint8_t> savedGame(s.Game() + kVictory, s.Game() + kPlayers + 8 * kPlayerSize);
    const uint32_t savedTowns = U32At(s.Game() + kTowns);
    // aiGetValueOfArtifact is our port on the image's state; the valued player 0 has the acting hero in its list in half
    // of the cases (a copy in the game's hero array).
    constexpr uint32_t kHeroes = 0x21620;
    const std::vector<uint8_t> savedHeroes(s.Game() + kHeroes, s.Game() + kHeroes + 156 * h3::game::kHeroStateSize);
    aitest::ArtifactValueStand av(s.exe, s.tables);
    CHECK(av.ok);
    int listed = 0, valued = 0;
    std::mt19937 ra(8080);  // its own stream: the cases stay as they were
    constexpr uint32_t kGameDifficulty = 0x1f6d8, kCmArmyGroups = 0x54c4;
    // The game's difficulty is set per case: restored at the end (later tests read it).
    const uint8_t savedDifficulty = s.Game()[kGameDifficulty];
    uint8_t* sa = ImageNew(0x100);
    uint8_t* cells = SearchCells();
    uint8_t* moat = SearchMoat();
    Put32(sa + 0x24, uint32_t(uintptr_t(cells)));
    Put32(sa + 0x68, uint32_t(uintptr_t(moat)));
    uint32_t* pfSlot = At<uint32_t>(kPathfinderPtr);
    const uint32_t savedPf = *pfSlot;
    *pfSlot = uint32_t(uintptr_t(sa));
    std::mt19937 r(2323);
    std::mt19937 r22(2222);  // coverage round 22's cases (their own stream)
    std::mt19937 rn(0x41ea7c);  // DI-Q8-9: every fight value 0 (its own stream)
    int zeroValueCases = 0, zeroValueRetreats = 0;
    int fewArtifacts = 0;
    h3::Random rng;
    Counter siege, cost, retreat, spell, next, loop, world, rngs;
    int retreats = 0, casts = 0, failedSieges = 0, nextCasts = 0, nextSpecial = 0;
    NextArmyTrace seen;  // nextArmy's paths summed over the cases
    int loopNone = 0, loopCatapult = 0, loopTactics = 0;
    int refused = 0;
    for (int it = 0; it < test::Cases(4800); ++it) {
        World w;
        RandomWorld(r, s, w);
        Battle& b = w.b;
        BattleField& f = b.field;
        uint32_t op = r() % 6;
        if (op == 2 && rp() % 2) op = 6;  // checkGetAIMove instead of aiCheckRetreat (a human side: its prompts)
        const int32_t mapKind = int32_t(r() % 3);
        Put32(s.Game() + ca::kMapKind, uint32_t(mapKind));
        const int32_t difficulty = int32_t(r() % 5);
        s.Game()[kGameDifficulty] = uint8_t(difficulty);
        b.tacticsPhase = 0;
        f.siege = r() % 3 == 0 ? int32_t(1 + r() % 3) : 0;
        f.hasTown = r() % 3 == 0;
        const bool standing = r() % 2;
        for (int32_t& wl : b.wallLevel) wl = int32_t(standing ? 1 + r() % 2 : r() % 3);
        for (int k = 0; k < 2; ++k) {
            static const int32_t kSummoned[] = {-1, -1, 0x70, 0x71, 0x72, 0x73};
            b.summonedElemental[size_t(k)] = kSummoned[r() % 6];
        }
        f.hasMoat = 0;
        b.obstacles.resize(1);
        b.obstacleIndex.fill(0);
        for (int k = 0; k < 2; ++k) {
            b.notAi[size_t(k)] = uint8_t(r() % 2);
            b.hasArmyGroup[size_t(k)] = false;
            for (int sk : {14, 15, 16, 17, 25}) w.heroes[k].secSkill[sk] = combat_stand::SkillLevel(r, sk);
            if (r() % 2) {
                w.heroes[k].bodyArtifacts[17].id = 0;  // a spellbook
                for (int sl : {7, 8, 9}) if (w.heroes[k].bodyArtifacts[sl].id == 0x7e) w.heroes[k].bodyArtifacts[sl].id = -1;
                w.heroes[k].spellPoints = int16_t(r() % 60);
            }
            for (int i = 0; i < kStacksPerSide; ++i) {
                BattleStack& st = b.stacks[size_t(k)][size_t(i)];
                st.info.speed = int32_t(r() % 10);
                if (r() % 6) st.spellDuration[kSpellBinding] = 0;
                if (r() % 4) st.spellDuration[kSpellSlow] = 0;
                for (int sp : {29, 30, 31, 32, 33, 59, 60, 61, 62, 70, 74})
                    if (r() % 4) st.spellDuration[sp] = 0;
                st.morale = int32_t(r() % 9) - 4;
                st.luck = int32_t(r() % 9) - 4;
                if (r() % 3 == 0) st.info.flags |= 1u << 26;  // done
                for (int32_t& lv : st.spellLevel) lv = int32_t(r() % 4);
                st.slowEffect = 0.5f;
            }
        }
        const bool stuck = r() % 5 == 0;
        if (stuck) {
            f.siege = int32_t(1 + r() % 3);
            f.siegeKind = 3;
            for (int32_t& wl : b.wallLevel) wl = int32_t(1 + r() % 2);
            for (int32_t j = 0; j < b.stackCount[0]; ++j) {
                BattleStack& st = b.stacks[0][size_t(j)];
                st.info.flags &= ~((1u << 1) | (1u << 2) | (1u << 5));
            }
            for (int32_t j = 0; j < b.stackCount[1]; ++j) {
                BattleStack& st = b.stacks[1][size_t(j)];
                const int32_t pos = st.position;
                if (pos < 0 || pos >= kHexCount || pos < s.constants.wallColumns[pos / 17])
                    st.info.flags |= kStackGone;
            }
        }
        const int32_t side = stuck ? 0 : int32_t(r() % 2);
        b.currentActiveSide = side;
        const StackRef cur = PickStack(r, b, side);
        if (cur.Null()) continue;
        b.currentMonSide = cur.side;
        b.currentMonIndex = cur.index;
        if (op == 4) {  // setNextArmy: the stack whose turn begins, sometimes a Wraith, a Faerie Dragon or an Enchanter
            BattleStack& st = b.At(cur);
            if (r() % 2) {
                st.type = std::array<int32_t, 3>{0x3d, 0x86, 0x88}[r() % 3];
                st.info = s.stats[size_t(st.type)];
                if (r() % 5 == 0) st.info.spellCharges = 0;
                ++nextSpecial;
            }
            if (ControllingSide(st) != side) continue;  // the retreat inputs are the acting side's
            b.tacticsPhase = uint8_t(r() % 10 == 0);
            b.waitPhase = uint8_t(r() % 4 == 0);
            for (int k = 0; k < 2; ++k) {
                b.spellsCast[size_t(k)] = int32_t(r() % 4 == 0);
                b.artifactCast[size_t(k)] = uint8_t(r() % 3 == 0);
                b.turnSinceLastEnchanter[size_t(k)] = int32_t(r() % 5);
                if (r() % 4 == 0) w.heroes[k].bodyArtifacts[5] = {0x81, -1};  // Angelic Alliance
                if (r() % 4 == 0) w.heroes[k].bodyArtifacts[6] = {0x84, -1};  // Armor of the Damned
            }
        }
        if (op == 5) {  // nextArmy: stacks done, waiting, with morale, started this round, incapacitated
            b.tacticsPhase = uint8_t(r() % 8 == 0);
            b.placementDepth = int32_t(r() % 3) - 1;
            b.waitPhase = uint8_t(r() % 4 == 0);
            for (int k = 0; k < 2; ++k) {
                b.spellsCast[size_t(k)] = int32_t(r() % 4 == 0);
                b.artifactCast[size_t(k)] = uint8_t(r() % 3 == 0);
                b.turnSinceLastEnchanter[size_t(k)] = int32_t(r() % 5);
                for (int32_t j = 0; j < b.stackCount[size_t(k)]; ++j) {
                    BattleStack& st = b.stacks[size_t(k)][size_t(j)];
                    if (r() % 25 == 0) {
                        st.type = std::array<int32_t, 4>{0x84, 0x94, 0x95, 0x91}[r() % 4];  // azure dragon, cart, tower, catapult
                        st.info = s.stats[size_t(st.type)];
                    }
                    if (r() % 4 == 0) st.info.flags |= 1u << 25;  // waiting
                    if (r() % 6 == 0) st.info.flags |= 1u << 24;  // good morale
                    if (r() % 3 == 0) st.info.flags &= ~(1u << 26);
                    st.isDone = uint8_t(r() % 3 == 0);
                    if (r() % 3) st.morale = -int32_t(r() % 4);
                }
            }
            if (cur.side == 0 && r() % 6 == 0) {
                BattleStack& st = b.At(cur);
                st.type = 0x91;
                st.info = s.stats[size_t(st.type)];
            }
        }
        // The owner's players and towns, the victory condition.
        const int8_t owner = int8_t(r() % 8);
        w.heroes[side].owner = owner;
        if (op == 5) w.heroes[1 - side].owner = owner;  // either side may act: the retreat inputs fit both
        uint8_t* towns = ImageNew(kTownCount * kPlayerSize);
        uint64_t full[kTownCount];
        for (int t = 0; t < kTownCount; ++t) {
            towns[t * kPlayerSize + 4] = uint8_t(r() % 9);
            full[t] = (uint64_t(r()) << 32 | r()) & ~((1ull << 5) | (1ull << 17));
            if (r() % 4) full[t] |= 1ull << 5;   // tavern
            if (r() % 2) full[t] |= 1ull << 17;  // special building
            std::memcpy(towns + t * kPlayerSize + 0x158, &full[t], 8);
        }
        const int defending = int(r() % kTownCount);
        if (f.hasTown) f.townType = towns[defending * kPlayerSize + 4];
        RetreatWorld rw;
        rw.difficulty = difficulty;
        rw.victoryType = int8_t(r() % 8 == 0 ? 5 : r() % 10);
        w.heroes[side].experience = int32_t(r() % 3 ? r() % 5000 : r() % 3000000);
        for (int k = 0; k < 2; ++k) {  // artifacts the tables know (the hero's raw bytes leave garbage in the backpack)
            for (h3::game::HeroArtifact& art : w.heroes[k].bodyArtifacts)
                if (art.id >= int32_t(s.db.artifacts.size())) art.id = -1;
            for (h3::game::HeroArtifact& art : w.heroes[k].backpack) {
                art.id = r() % 4 ? -1 : int32_t(r() % s.db.artifacts.size());
                art.extra = -1;
            }
        }
        if (op == 2 && r22() % 3 == 0) {
            // Coverage round 22 (its own stream): the retreating hero with at most one worn artifact and an empty
            // backpack, its experience at 2000 or more: the artifacts' total lands in 1..5000 and the retreat
            // threshold takes its middle step (GOG 0x41e9d3).
            HeroState& h = w.heroes[side];
            const int keep = int(r22() % 19);
            for (int sl = 0; sl < 19; ++sl)
                if (sl != keep) h.bodyArtifacts[size_t(sl)] = {-1, -1};
            for (h3::game::HeroArtifact& art : h.backpack) art = {-1, -1};
            h.backpackCount = 0;
            h.experience = int32_t(2000 + r22() % 20000);
            ++fewArtifacts;
        }
        if (r() % 2) {  // a weak side: most of its stacks down to one creature
            for (int32_t j = 0; j < b.stackCount[size_t(side)]; ++j)
                if (r() % 3 && !(j == cur.index && side == cur.side)) b.stacks[size_t(side)][size_t(j)].count = 1;
        }
        rw.victoryHeroId = r() % 2 ? w.heroes[side].id : int32_t(r() % 156);
        rw.playerId = 0;
        rw.defendingBuilt = full[defending];
        for (int p = 0; p < 8; ++p) {
            uint8_t* pe = s.Game() + kPlayers + p * kPlayerSize;
            pe[1] = 0;
            if (p == 0 && ra() % 2) {  // the acting hero valued for player 0
                HeroState copy = w.heroes[side];
                copy.owner = 0;
                copy.x = copy.y = copy.z = -1;
                for (int i = 0; i < 7; ++i) {
                    copy.armyTypes[i] = ra() % 3 ? int32_t(ra() % 145) : -1;
                    copy.armyCounts[i] = copy.armyTypes[i] < 0 ? 0 : int32_t(1 + ra() % 50);
                }
                for (h3::game::HeroArtifact& art : copy.bodyArtifacts) {
                    if (art.id >= int32_t(s.db.artifacts.size())) art.id = -1;
                    if (art.id == 1) art.extra = int32_t(ra() % 70);
                }
                PutHero(s.Game() + kHeroes + size_t(copy.id) * h3::game::kHeroStateSize, copy);
                pe[1] = 1;
                Put32(pe + 8, uint32_t(copy.id));
                ++listed;
            }
            const int n = p == owner ? int(1 + r() % 3) : int(r() % 4);
            pe[0x3e] = uint8_t(n);
            for (int t = 0; t < n; ++t) pe[0x40 + t] = uint8_t(r() % 40 == 0 ? -1 : int(r() % kTownCount));
            Put32(pe + 0xb4, uint32_t(r() % 3 ? r() % 200000 : r() % 20000));
            if (p == owner) {
                rw.gold = int32_t(U32At(pe + 0xb4));
                for (int t = 0; t < n; ++t) {
                    const int8_t id = int8_t(pe[0x40 + t]);
                    RetreatWorld::Town tn;
                    tn.exists = id >= 0;
                    if (id >= 0) {
                        tn.built = full[id];
                        tn.defending = f.hasTown && id == defending;
                    }
                    rw.towns.push_back(tn);
                }
            }
        }
        DialogAnswers answers;
        if (op == 6) {  // the side's player human or not; the other side the same player or none
            const bool human = rp() % 4 != 0;
            for (int k = 0; k < 2; ++k) {
                b.playerIds[size_t(k)] = owner;
                b.notAi[size_t(k)] = uint8_t(human);
            }
            if (rp() % 4 == 0) {
                b.playerIds[size_t(1 - side)] = -1;
                b.notAi[size_t(1 - side)] = 0;
            }
            rw.playerId = owner;  // aiCheckRetreat values the hero's artifacts for m_playerIds[side]
            s.Game()[kPlayers + uint32_t(owner) * kPlayerSize + 0xe2] = uint8_t(human);
            b.autoRetreat = uint8_t(rp() % 3 != 0);
            for (int k = 0; k < 3; ++k) answers.answers.push_back(uint8_t(rp() % 2));
            humanMoves += human;
        }
        s.Game()[kVictory] = uint8_t(rw.victoryType);
        Put32(s.Game() + kVictory + 0x34, uint32_t(rw.victoryHeroId));
        Put32(s.Game() + kTowns, uint32_t(uintptr_t(towns)));
        rw.artifactValue = [&](const h3::game::HeroArtifact& art, int32_t player) {
            const std::optional<int32_t> v = av.Value(art, player);
            valued += v && *v > 10;
            return v;
        };
        // DI-Q8-9: every stack's fight value 0 (a modded CRTRAITS.TXT AI value): aiCheckRetreat's ratio is 0 / 0, a NaN;
        // FCOMP leaves C0 set (unordered) and the original retreats (GOG 0x41ea7c..0x41eaa2).
        const bool zeroValues = op == 2 && rn() % 3 == 0;
        if (zeroValues)
            for (auto& sideStacks : b.stacks)
                for (BattleStack& x : sideStacks) x.info.fightValue = 0;
        WriteWorld(s, w);
        if (f.hasTown) {  // the defending town is the owner's town record (as the image compares pointers)
            std::memcpy(towns + defending * kPlayerSize, w.town.data(), std::min<size_t>(w.town.size(), kPlayerSize));
            std::memcpy(towns + defending * kPlayerSize + 0x158, &full[defending], 8);
            Put32(s.cm + ca::kCmTown, uint32_t(uintptr_t(towns + defending * kPlayerSize)));
        }
        Put32(s.cm + kCmArmyGroups, 0);
        Put32(s.cm + kCmArmyGroups + 4, 0);
        Put32(s.cm + kCmAutoCombat, 1);
        s.cm[0x1402f] = b.autoRetreat;
        std::unique_ptr<human_stand::Patches> patches;
        if (op == 6) {
            patches = std::make_unique<human_stand::Patches>();
            human_stand::Patches::Script(answers.answers);
        }
        for (int k = 0; k < 2; ++k) Put32(s.cm + kCmSprites + 4 * k, uint32_t(uintptr_t(sprites[k])));
        uint8_t* obs = ImageNew(0x18);
        obs[9] = uint8_t(b.obstacles[0].ownerSide);
        Put32(s.cm + 0x13d58 + 4, uint32_t(uintptr_t(obs)));
        Put32(s.cm + 0x13d58 + 8, uint32_t(uintptr_t(obs + 0x18)));
        Put32(s.cm + 0x13d58 + 12, uint32_t(uintptr_t(obs + 0x18)));
        for (int k = 0; k < kHexCount * 0x1e; ++k) cells[k] = uint8_t(r());
        for (int k = 0; k < 256; ++k) moat[k] = uint8_t(r() % 2);
        av.Read(s.Game());
        World ours = w;
        const CombatContext c = s.Context(ours.b.field, mapKind);
        const uint32_t seed = r();
        Seed(rng, seed);
        CombatSearch q;
        const std::vector<uint8_t> snapshot = Snapshot(s);
        if ((op == 1) && !w.hasHero[side]) continue;
        std::optional<int32_t> o;
        int32_t i = 0;
        const bool check = r() % 4 != 0;
        NextArmyTrace trace;
        const bool catapultActs = b.currentMonSide == 0 && b.At(cur).type == 0x91;
        if (op == 0) {
            const std::optional<bool> v = FailedSiege(ours.b, c);
            if (v) o = int32_t(*v);
        } else if (op == 1) {
            o = SurrenderCost(ours.b, c);
        } else if (op == 2) {
            const std::optional<bool> v = AiCheckRetreat(ours.b, q, rw, pk, c, rng);
            if (v) o = int32_t(*v);
        } else if (op == 3) {
            const std::optional<bool> v = DoSpellAi(ours.b, q, rw, pk, c, rng);
            if (v) o = int32_t(*v);
        } else if (op == 6) {
            LoopInputs in;
            in.search = &q;
            in.retreat = &rw;
            in.path = &pk;
            std::array<int32_t, 8> gold{};
            for (int p = 0; p < 8; ++p) gold[size_t(p)] = int32_t(U32At(s.Game() + kPlayers + p * kPlayerSize + 0xb4));
            in.gold = &gold;
            in.answers = &answers;
            in.surrenderCost = int32_t(0x5ec0ffee);
            *costVar = in.surrenderCost;
            if (CheckGetAiMove(ours.b, in, c, rng)) o = in.surrenderCost;
        } else if (op == 5) {
            const std::optional<bool> v =
                NextArmy(ours.b, check,
                         {ours.hasHero[0] ? &ours.heroes[0] : nullptr, ours.hasHero[1] ? &ours.heroes[1] : nullptr}, q,
                         rw, pk, c, rng, &trace);
            if (v) o = int32_t(*v);
        } else {
            const std::optional<bool> v =
                SetNextArmy(ours.b, cur.side, cur.index,
                            {ours.hasHero[0] ? &ours.heroes[0] : nullptr, ours.hasHero[1] ? &ours.heroes[1] : nullptr},
                            q, rw, pk, c, rng);
            if (v) o = int32_t(*v);
        }
        if (!o) {
            ++refused;
            continue;
        }
        ref::CallCdecl<void>(ca::kSrand, seed);
        if (op == 0) i = int32_t(ref::CallThis<bool>(kFailedSiege, Vp(s.cm)));
        else if (op == 1) i = ref::CallThis<int32_t>(kSurrenderCost, Vp(s.cm));
        else if (op == 2) i = int32_t(ref::CallThis<bool>(kCheckRetreat, Vp(s.cm)));
        else if (op == 3) i = int32_t(ref::CallThis<bool>(kDoSpellAi, Vp(s.cm)));
        else if (op == 5) i = int32_t(ref::CallThis<bool>(kNextArmy, Vp(s.cm), int32_t(check)));
        else if (op == 6) {
            ref::CallThis<void>(kCheckGetAiMove, Vp(s.cm));
            i = *costVar;
        }
        else {
            ref::CallThis<void>(kSetNextArmy, Vp(s.cm), int32_t(cur.side), int32_t(cur.index));
            i = *o;  // void: the combat manager says it
        }
        Counter& k = op == 0 ? siege : op == 1 ? cost : op == 2 ? retreat : op == 3 ? spell : op == 4 ? next
                   : op == 6 ? getMove : loop;
        if (op == 6) {
            dialogs.Check(int(answers.shown.size()) == human_stand::Patches::Dialogs(),
                          "it " + Str(it) + " dialogs " + Str(int(answers.shown.size())) + "/" +
                              Str(human_stand::Patches::Dialogs()));
            for (int32_t id : answers.shown) {
                prompts[0] += id == kTextRetreatOverwhelmed;
                prompts[1] += id == kTextSaveArmyPrompt;
            }
            moveRetreats += ours.b.nextAction == 4;
            moveSurrenders += ours.b.nextAction == 5;
        }
        k.Check(i == *o, "it " + Str(it) + " op " + Str(int(op)) + ": " + Str(i) + "/" + Str(*o));
        if (op == 0) failedSieges += *o;
        if (op == 2) retreats += *o;
        zeroValueCases += zeroValues;
        zeroValueRetreats += zeroValues && *o == 1;
        if (op == 3) casts += *o;
        if (op == 4) nextCasts += *o;
        if (op == 5) {
            seen.incapacitated += trace.incapacitated;
            seen.badMorale += trace.badMorale;
            seen.fear += trace.fear;
            seen.secondPhase += trace.secondPhase;
            nextCasts += trace.aiCast;
            loopNone += *o == 0;
            loopCatapult += catapultActs;
            loopTactics += w.b.tacticsPhase;
        }
        const std::string d = DiffWorld(s, ours, snapshot, [&ours](uint8_t* e) { e[0x1402f] = ours.b.autoRetreat; });
        world.Check(d.empty(), "it " + Str(it) + " op " + Str(int(op)) + " world: " + d);
        rngs.Check(SameRng(rng), "it " + Str(it) + " rng");
    }
    *pfSlot = savedPf;
    *advSlot = savedAdv;
    s.Game()[kGameDifficulty] = savedDifficulty;
    std::memcpy(s.Game() + kVictory, savedGame.data(), savedGame.size());
    Put32(s.Game() + kTowns, savedTowns);
    std::memcpy(s.Game() + kHeroes, savedHeroes.data(), savedHeroes.size());
    std::printf("  failedSiege %d (failed %d), getSurrenderCost %d, aiCheckRetreat %d (retreat %d), doSpellAI %d "
                "(cast %d), setNextArmy %d (special stacks %d, AI casts %d), refused %d; heroes listed %d, artifacts "
                "valued above 10: %d\n", siege.runs, failedSieges, cost.runs, retreat.runs, retreats, spell.runs, casts, next.runs,
                nextSpecial, nextCasts, refused, listed, valued);
    std::printf("  nextArmy %d (none left %d, after a catapult %d, tactics %d; skipped: incapacitated %d, bad morale %d, "
                "fear %d; wait phase begun %d)\n", loop.runs, loopNone, loopCatapult, loopTactics, seen.incapacitated,
                seen.badMorale, seen.fear, seen.secondPhase);
    std::printf("  retreating heroes with at most one artifact (cov22) %d\n", fewArtifacts);
    std::printf("  aiCheckRetreat with every fight value 0 (DI-Q8-9) %d, retreated %d\n", zeroValueCases,
                zeroValueRetreats);
    *costVar = savedCost;
    std::printf("  checkGetAIMove %d (human sides %d; retreats %d, surrenders %d; prompts: overwhelmed %d, buy the army "
                "%d)\n", getMove.runs, humanMoves, moveRetreats, moveSurrenders, prompts[0], prompts[1]);
    for (const Counter* k : {&siege, &cost, &retreat, &spell, &next, &loop, &world, &rngs, &getMove, &dialogs})
        CHECK_EQ(k->bad, 0);
    if (!g_bias) {  // the counts of rare events: of the plain generator only (Diff_Combat*_Biased reruns)
    CHECK(getMove.runs > 0 && prompts[0] > 0 && moveRetreats > 0);
    CHECK(next.runs > 0 && listed > 0 && valued > 0);
    CHECK(nextCasts > 0);
    CHECK(loop.runs > 0 && loopNone > 0 && loopCatapult > 0 && loopTactics > 0);
    CHECK(seen.incapacitated > 0 && seen.badMorale > 0 && seen.fear > 0 && seen.secondPhase > 0);
    }
}

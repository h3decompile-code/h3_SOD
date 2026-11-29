#pragma once
// The hero test stand shared by the hero diff tests: the image's addresses, a game object made by the game's
// constructor, the trait tables loaded on both sides, random game heroes and worlds, and synthetic trait and artifact
// tables written into the image's layout (h3/game/hero_*.h).
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <random>
#include <string>
#include <vector>

#include "difftest/h3m_stand.h"
#include "h3/game/database.h"
#include "h3/game/hero_state.h"
#include "test.h"
#include "difftest/leak_trace.h"

namespace herotest {
using namespace h3::game;
using h3mtest::At;
using h3mtest::Ptr;
using h3mtest::U32At;
using h3mtest::VcStr;

namespace hs {
constexpr ref::Addr kGameCtor = {0x4cdbe0, 0x4cdce0};       // thiscall game::game()
constexpr ref::Addr kNew = {0x617492, 0x616532};            // cdecl operator new(size)
constexpr ref::Addr kSrand = {0x61841f, 0x6174af};          // cdecl srand(seed)
constexpr ref::Addr kRand = {0x61842c, 0x6174bc};           // cdecl rand()
constexpr ref::Addr kStrAssign = {0x404180, 0x404140};      // thiscall H3String::Assign(const char*, size_t)
constexpr ref::Addr kInitialize = {0x4d8990, 0x4d86a0};     // thiscall hero::initialize(short)
constexpr ref::Addr kSetupOrigData = {0x4bee60, 0x4bef60};  // thiscall game::setupOrigData()
constexpr ref::Addr kNewMap = {0x4bfb30, 0x4bfc30};         // thiscall game::newMap(file, heroes, campaign, mapKind)
constexpr uint32_t kNewMapLoopEnd = 0x79;                   // the first instruction after the hero loop (both builds)
constexpr ref::Addr kRandomArmies = {0x4c93f0, 0x4c94f0};   // thiscall game::setRandomHeroArmies(hero, _, bool)
constexpr ref::Addr kGiveSS = {0x4e2540, 0x4e2250};         // thiscall hero::giveSS(skill, increase) -> int
constexpr ref::Addr kMobility = {0x4e5000, 0x4e4ce0};       // thiscall hero::getMobility() -> int
constexpr ref::Addr kGiveArtifact = {0x4e32e0, 0x4e2fe0};   // thiscall hero::giveArtifact(art*, bool, bool) -> u8
constexpr ref::Addr kCanEquip = {0x4e27c0, 0x4e24d0};       // thiscall hero::canEquipArtifactInEmptySlot(id, slot) -> u8
constexpr ref::Addr kWielding = {0x4d9460, 0x4d9170};       // thiscall hero::isWieldingArtifact(id) -> u8
constexpr ref::Addr kUpdateSpells = {0x4d9840, 0x4d9550};   // thiscall hero::updateSpellList()
constexpr ref::Addr kUpgrade = {0x47aad0, 0x47b150};        // fastcall upgradedCreatureType(creature) -> creature
constexpr ref::Addr kInitCreatures = {0x47abc0, 0x47b240};  // fastcall() -> u8 (crtraits.txt)
constexpr ref::Addr kArtMasksCtor = {0x44c8d0, 0x44d180};   // cdecl(): static ctor of the slot masks
constexpr ref::Addr kArtCombosCtor = {0x44c630, 0x44cee0};  // cdecl(): static ctor of the combinations
constexpr ref::Addr kInitArtifacts = {0x44ca20, 0x44d2d0};  // fastcall() -> u8 (artraits.txt, artslots.txt)
constexpr ref::Addr kInitSpells = {0x59e390, 0x59e520};     // fastcall() -> u8 (sptraits.txt)
constexpr ref::Addr kInitHeroes = {0x4e6850, 0x4e6530};     // fastcall() -> u8 (hotraits.txt)
constexpr ref::Addr kInitClasses = {0x4e69d0, 0x4e66b0};    // fastcall() -> u8 (hctraits.txt)
constexpr ref::Addr kInitSpecs = {0x4d7410, 0x4d7120};      // fastcall() -> u8 (HeroSpec.txt, stays cached)
constexpr ref::Addr kInitBallistics = {0x4d74b0, 0x4d71c0}; // fastcall() -> u8 (ballist.txt, movement.txt)
constexpr ref::Addr kHeroInfoPtr = {0x67dce8, 0x67cd08};
constexpr ref::Addr kClassPtr = {0x67dcec, 0x67cd0c};
constexpr ref::Addr kSpecPtr = {0x679c80, 0x678ca0};
constexpr ref::Addr kCreaturesPtr = {0x6747b0, 0x6737d0};
constexpr ref::Addr kArtSlotsPtr = {0x660b64, 0x65fb94};
constexpr ref::Addr kArtifactsPtr = {0x660b68, 0x65fb98};
constexpr ref::Addr kCombosPtr = {0x660b6c, 0x65fb9c};
constexpr ref::Addr kMain = {0x699538, 0x698560};
constexpr ref::Addr kAdvManager = {0x6992b8, 0x6982e0};
constexpr ref::Addr kCampaign = {0x69779c, 0x6967bc};
constexpr ref::Addr kLobby = {0x69fb80, 0x69eb9c};
constexpr ref::Addr kGameWon = {0x69956c, 0x698594};
constexpr ref::Addr kGrailFinder = {0x69955c, 0x698584};
constexpr ref::Addr kMonthType = {0x698884, 0x6978a4};
constexpr ref::Addr kMonthCreature = {0x697798, 0x6967b8};
constexpr ref::Addr kWeekType = {0x6977a0, 0x6967c0};
constexpr ref::Addr kWeekCreature = {0x69844c, 0x69746c};
constexpr ref::Addr kNewMapFlag = {0x698450, 0x697470};
constexpr ref::Addr kGeneralText = {0x6a5dc4, 0x6a4ddc};    // genrltxt.txt resource: lines vector at +0x20
constexpr ref::Addr kOne = {0x63b6e0, 0x63a6c0};
constexpr ref::Addr kIntelligenceSpec = {0x63eae0, 0x63dac0};
constexpr ref::Addr kLogisticsPerLevel = {0x63eae4, 0x63dac4};
constexpr ref::Addr kLighthouseMask = {0x66ce20, 0x66be40};
constexpr ref::Addr kNibbleBits = {0x67729c, 0x6762bc};
constexpr ref::Addr kEmptyString = {0x691260, 0x690280};
constexpr ref::Addr kMoveLand = {0x698ae8, 0x697b08};       // i32[21]
constexpr ref::Addr kMoveSea = {0x698b3c, 0x697b5c};        // i32[4]
constexpr ref::Addr kMoveBonus[6] = {{0x698b4c, 0x697b6c}, {0x698b50, 0x697b70}, {0x698b54, 0x697b74},
                                     {0x698b58, 0x697b78}, {0x698ae4, 0x697b04}, {0x698b5c, 0x697b7c}};
// Game object fields.
constexpr uint32_t kDisabledShrines = 0x04, kDisabledSpells = 0x4a, kSetups = 0xa4;
constexpr uint32_t kCampaignMapIndex = 0x1f45a, kBigCampaignIndex = 0x1f45c;
constexpr uint32_t kMapKind = 0x1f698, kDifficulty = 0x1f6d8, kPlayers = 0x20ad0, kTowns = 0x21614;
constexpr uint32_t kHeroOwner = 0x4df18, kHiredBy = 0x4dfb4, kMines = 0x4e38c;
}  // namespace hs

inline bool Eng() { return ref::CurrentBuild() != ref::Build::Rus; }
inline int32_t I32(const uint8_t* p) { return int32_t(U32At(p)); }
inline void Put32(uint8_t* p, uint32_t v) { std::memcpy(p, &v, 4); }
inline uint8_t* HeroAt(uint8_t* g, int i) { return g + kGameHeroes + size_t(i) * kHeroStateSize; }

inline uint8_t* NewGame() {
    uint8_t* g = static_cast<uint8_t*>(ref::CallCdecl<void*>(hs::kNew, unsigned(h3mtest::a::kGameSize)));
    std::memset(g, 0, h3mtest::a::kGameSize);
    ref::CallThis<void*>(hs::kGameCtor, static_cast<void*>(g));
    leaktrace::TrackObject(g, leaktrace::kGameDtor);  // destroyed after the test (leak_trace.h)
    return g;
}

// A VC6 string of the image gets our content through the image's own H3String::Assign.
inline void PutVcStr(uint8_t* s, const std::string& v) {
    if (VcStr(s) != v) ref::CallThis<void*>(hs::kStrAssign, static_cast<void*>(s), v.c_str(), unsigned(v.size()));
}

// Our hero into the image's record (every field, the biography through the image's string).
inline void WriteHero(uint8_t* e, const HeroState& h) {
    uint8_t buf[kHeroStateSize];
    std::memcpy(buf, e, sizeof buf);
    HeroToBytes(h, buf);
    std::memcpy(e, buf, kHeroBiographyOffset);
    std::memcpy(e + kHeroBiographyOffset + 16, buf + kHeroBiographyOffset + 16, kHeroStateSize - kHeroBiographyOffset - 16);
    PutVcStr(e + kHeroBiographyOffset, h.biography);
}

inline HeroState ReadHero(const uint8_t* e) {
    HeroState h;
    HeroFromBytes(e, h);
    h.biography = VcStr(e + kHeroBiographyOffset);
    return h;
}

// The fields where the image's record differs from ours: "name[first byte] image/ours ...", empty if none.
inline std::string DiffHero(const uint8_t* e, const HeroState& h) {
    uint8_t buf[kHeroStateSize] = {};
    HeroToBytes(h, buf);
    std::string out;
    for (const HeroField& f : HeroFields()) {
        if (std::memcmp(e + f.offset, buf + f.offset, f.size) == 0) continue;
        uint32_t k = 0;
        while (e[f.offset + k] == buf[f.offset + k]) ++k;
        char tmp[96];
        std::snprintf(tmp, sizeof tmp, "%s[+%u] %02x/%02x ", f.name, k, e[f.offset + k], buf[f.offset + k]);
        out += tmp;
    }
    if (VcStr(e + kHeroBiographyOffset) != h.biography) out += "biography ";
    return out;
}

inline std::string RandomText(std::mt19937& r, size_t maxLen) {
    std::string s(r() % (maxLen + 1), ' ');
    for (char& c : s) c = char(0x20 + r() % 0x5f);
    return s;
}

// A hero record of random bytes with a random biography.
inline HeroState RandomHero(std::mt19937& r) {
    uint8_t raw[kHeroStateSize];
    for (uint8_t& b : raw) b = uint8_t(r());
    HeroState h;
    HeroFromBytes(raw, h);
    h.biography = r() % 3 == 0 ? std::string() : RandomText(r, 40);
    return h;
}

// A random hero in a state the game can reach for the functions that read it: an id 0..155, creatures or -1, skill
// levels mostly 0..3 (Navigation always: other levels read neighbouring globals), body artifacts (some of the
// movement ones and combinations), a few blocked slots, a backpack filled from the start with a matching count.
// ownerAny: also owners 0..7.
inline HeroState GameHero(std::mt19937& r, bool ownerAny) {
    HeroState h = RandomHero(r);
    h.id = int32_t(r() % kHeroCount);
    for (int k = 0; k < 7; ++k) {
        h.armyTypes[k] = r() % 3 == 0 ? -1 : int32_t(r() % kCreatureCount);
        h.armyCounts[k] = int32_t(r() % 100);
    }
    for (int8_t& s : h.secSkill) s = int8_t(r() % 8 == 0 ? r() : r() % 4);
    h.secSkill[5] = int8_t(r() % 4);
    h.secSkillCount = int32_t(r() % 11) - 1;
    h.flags = uint32_t(r()) & ~(0x1000000u | 0x40000u);
    if (r() % 3 == 0) h.flags |= 0x40000u;    // in a boat
    if (r() % 16 == 0) h.flags |= 0x1000000u;  // the speed cheat
    static const int8_t kOwners[] = {-1, -1, -1, 8, 100, -2, -128};
    h.owner = ownerAny && r() % 2 ? int8_t(r() % 8) : kOwners[r() % 7];
    h.level = int16_t(r() % 4 == 0 ? r() : 1 + r() % 40);
    static const int32_t kMovers[] = {70, 71, 98, 123, 129, 130, 131, 132, 133, 134, 135, 136, 137, 138, 139, 140};
    for (int k = 0; k < kArtifactSlotCount; ++k) {
        HeroArtifact& a = h.bodyArtifacts[k];
        a.id = r() % 3 == 0 ? -1 : (r() % 4 == 0 ? kMovers[r() % 16] : int32_t(r() % kArtifactCount));
        a.extra = a.id == 1 ? int32_t(r() % kHeroSpellCount) : -1;
    }
    for (uint8_t& b : h.blockedSlots) b = uint8_t(r() % 6 == 0 ? 1 + r() % 3 : 0);
    const int n = r() % 20 == 0 ? kBackpackSize : int(r() % 12);
    for (int k = 0; k < kBackpackSize; ++k) {
        h.backpack[k].id = k < n ? int32_t(r() % kArtifactCount) : -1;
        h.backpack[k].extra = h.backpack[k].id == 1 ? int32_t(r() % kHeroSpellCount) : -1;
    }
    h.backpackCount = uint8_t(n);
    for (uint8_t& s : h.learnedSpells) s = uint8_t(r() % 5 == 0 ? (r() % 4 == 0 ? 2 : 1) : 0);
    return h;
}

// The game state getMobility, canEquip and setRandomHeroArmies read, in the image's game object.
struct WorldBuffers {
    std::vector<uint8_t> mines, towns;
};
inline void PutWorld(uint8_t* g, const HeroWorld& w, WorldBuffers& b) {
    Put32(g + hs::kMapKind, uint32_t(w.mapKind));
    g[hs::kDifficulty] = uint8_t(w.difficulty);
    for (int p = 0; p < 8; ++p) {
        uint8_t* e = g + hs::kPlayers + 0x168 * p;
        e[0xe2] = w.players[size_t(p)].isHuman;
        Put32(e + 0x34, uint32_t(w.players[size_t(p)].aiType));
    }
    b.mines.assign(w.mines.size() * 0x40 + 0x40, 0);
    for (size_t i = 0; i < w.mines.size(); ++i) {
        b.mines[0x40 * i] = uint8_t(w.mines[i].owner);
        b.mines[0x40 * i + 1] = uint8_t(w.mines[i].type);
    }
    b.towns.assign(w.towns.size() * 0x168 + 0x168, 0);
    for (size_t i = 0; i < w.towns.size(); ++i) {
        b.towns[0x168 * i + 1] = uint8_t(w.towns[i].owner);
        b.towns[0x168 * i + 4] = w.towns[i].type;
        std::memcpy(&b.towns[0x168 * i + 0x150], w.towns[i].built, 8);
    }
    auto vec = [&](uint32_t off, std::vector<uint8_t>& v, size_t used, bool null) {
        Put32(g + off, null ? 0 : uint32_t(uintptr_t(v.data())));
        Put32(g + off + 4, null ? 0 : uint32_t(uintptr_t(v.data() + used)));
    };
    vec(hs::kMines, b.mines, w.mines.size() * 0x40, w.mines.empty());
    vec(hs::kTowns, b.towns, w.towns.size() * 0x168, w.towns.empty());
    *At<uint8_t>(hs::kCampaign) = w.campaign ? 1 : 0;
    g[hs::kCampaignMapIndex] = uint8_t(w.campaignMapIndex);
    Put32(g + hs::kBigCampaignIndex, uint32_t(w.bigCampaignIndex));
}
inline void ClearWorld(uint8_t* g) {
    for (uint32_t off : {hs::kMines, hs::kMines + 4, hs::kTowns, hs::kTowns + 4}) Put32(g + off, 0);
    *At<uint8_t>(hs::kCampaign) = 0;
}

inline HeroWorld RandomWorld(std::mt19937& r) {
    HeroWorld w;
    w.rus = !Eng();
    w.mapKind = int32_t(r() % 3);
    w.difficulty = int8_t(r() % 6 == 0 ? r() : r() % 5);
    for (HeroWorld::Player& p : w.players) {
        p.isHuman = uint8_t(r() % 2 ? 0 : 1 + r() % 3);
        p.aiType = int32_t(r() % 4);
    }
    for (int i = int(r() % 6); i > 0; --i)
        w.mines.push_back({int8_t(r() % 3 ? int(r() % 9) - 1 : int(r() % 256)), int8_t(r() % 2 ? 100 : int(r() % 8))});
    for (int i = int(r() % 5); i > 0; --i) {
        HeroWorld::Town t;
        t.type = uint8_t(r() % 2 ? 0 : r() % 9);
#ifdef H3_HD_STAND
        t.owner = int8_t(int(r() % 9) - 1);  // the HD stand: SoD_SP's MovementBugs reads the owner
#endif
        t.built[0] = uint32_t(r()) & (r() % 2 ? 0xffffffffu : ~0x20000u);
        t.built[1] = uint32_t(r() % 3 == 0 ? r() : 0);
        w.towns.push_back(t);
    }
    return w;
}

// Points one of the image's table pointers at our buffer for the scope; restores it.
struct TablePointer {
    uint32_t* slot;
    uint32_t saved;
    TablePointer(ref::Addr ptr, const void* table) : slot(At<uint32_t>(ptr)), saved(*slot) {
        *slot = uint32_t(uintptr_t(table));
    }
    ~TablePointer() { *slot = saved; }
};

// The test stand: the image's trait tables by its own loaders, ours by our early-setup chain from the same files, a
// game object made by the game's constructor (pH3Main points at it).
struct HeroStand {
    h3mtest::MapStand st;
    h3::res::ExeImage exe;
    GameDatabase db;
    HeroConstants constants;
    uint8_t* g = nullptr;
    bool ok = false;

    HeroStand() : st(test::OriginalDir()) {
        if (!st.Ready()) return;
        if (!exe.Open(ref::ExePath())) return;
        const ExeLayout layout = ref::ExeFor<ExeLayout>();
        if (!LoadEarlySetupData(st.rc, exe, layout, db, false)) return;
        if (!LoadHeroConstants(exe, ref::ExeFor<HeroExeData>(), constants)) return;
        ref::CallCdecl<void>(hs::kArtMasksCtor);
        ref::CallCdecl<void>(hs::kArtCombosCtor);
        for (ref::Addr init : {hs::kInitCreatures, hs::kInitArtifacts, hs::kInitSpells, hs::kInitHeroes, hs::kInitClasses,
                               hs::kInitSpecs, hs::kInitBallistics})
            if (ref::CallFast<uint8_t>(init) != 1) return;
        g = NewGame();
        h3mtest::MapStand::Use(g);
        ok = true;
    }
    ~HeroStand() {
        if (g) ClearWorld(g);
        // HeroSpec.txt stays in the image's cache after its loader: release it so later tests start with a clean cache.
        h3mtest::PurgeRefCache("HeroSpec.txt");
    }
    HeroTables Tables() const {
        HeroTables t;
        t.heroes = &db.heroes;
        t.classes = &db.heroClasses;
        t.specialties = &db.heroSpecialties;
        t.creatures = &db.creatures;
        t.artifacts = &db.artifacts;
        t.artifactSlots = &db.artifactSlots;
        t.spells = &db.spells;
        t.movement = &db.movement;
        t.constants = &constants;
        return t;
    }
};


// Random trait tables (hero info, classes, specialties, creature town/level/speed, movement) in the image's layout,
// pointed to by the image's table pointers, and the same in ours.
struct SyntheticTables {
    std::vector<uint8_t> heroes, classes, specs, creatures;
    std::vector<std::string> names;
    std::vector<HeroInfo> ourHeroes;
    std::vector<HeroClassInfo> ourClasses;
    std::vector<HeroSpecialty> ourSpecs;
    std::vector<CreatureInfo> ourCreatures;
    MovementTable movement;
    uint8_t savedMovement[(21 + 4) * 4 + 6 * 4];

    SyntheticTables(std::mt19937& r, const HeroStand& s)
        : heroes(kHeroCount * 0x5c), classes(kHeroClassCount * 0x40), specs(kHeroCount * 0x28), names(kHeroCount),
          ourHeroes(kHeroCount), ourClasses(kHeroClassCount), ourSpecs(kHeroCount), ourCreatures(s.db.creatures) {
        const uint8_t* realCreatures = Ptr(At<uint8_t>(hs::kCreaturesPtr));
        creatures.assign(realCreatures, realCreatures + kCreatureCount * 0x74);
        for (int i = 0; i < kHeroCount; ++i) {
            HeroInfo& h = ourHeroes[size_t(i)];
            h.female = int32_t(r() % 2);
            h.heroClass = int32_t(r() % kHeroClassCount);
            for (int k = 0; k < 2; ++k) {
                // Skills NONE, the same skill twice (giveSS adds), Logistics/Navigation/Intelligence, any skill.
                static const int32_t kSkills[] = {2, 5, 24};
                const uint32_t pick = r() % 8;
                h.skill[k][0] = pick == 0 ? -1 : pick == 1 && k == 1 ? h.skill[0][0] : pick <= 3 ? kSkills[r() % 3]
                                                                                              : int32_t(r() % 28);
                // Levels up to 5 (capped at 3), sometimes any byte (a negative level stays and indexes the Intelligence
                // table below its start).
                h.skill[k][1] = r() % 8 == 0 ? int32_t(int8_t(r())) : int32_t(r() % 6);
            }
            h.hasSpellbook = uint8_t(r() % 2);
            h.startingSpell = r() % 3 == 0 ? -1 : int32_t(r() % kHeroSpellCount);
            static const int32_t kSpecial[] = {-1, 146, 147, -1};
            for (int k = 0; k < 3; ++k) {
                h.armyType[k] = r() % 4 == 0 ? kSpecial[r() % 4] : int32_t(r() % kCreatureCount);
                h.armyLow[k] = int32_t(r() % 8 == 0 ? int32_t(r() % 2000) - 1000 : int32_t(r() % 30));
                h.armyHigh[k] = r() % 8 == 0 ? h.armyLow[k] : h.armyLow[k] + int32_t(r() % 20) - 3;
            }
            h.name = RandomText(r, 20);
            names[size_t(i)] = h.name;
            uint8_t* e = &heroes[size_t(i) * 0x5c];
            Put32(e + 0x00, uint32_t(h.female));
            Put32(e + 0x08, uint32_t(h.heroClass));
            for (int k = 0; k < 2; ++k) {
                Put32(e + 0x0c + 8 * k, uint32_t(h.skill[k][0]));
                Put32(e + 0x10 + 8 * k, uint32_t(h.skill[k][1]));
            }
            e[0x1c] = h.hasSpellbook;
            Put32(e + 0x20, uint32_t(h.startingSpell));
            for (int k = 0; k < 3; ++k) {
                Put32(e + 0x24 + 4 * k, uint32_t(h.armyType[k]));
                Put32(e + 0x44 + 8 * k, uint32_t(h.armyLow[k]));
                Put32(e + 0x48 + 8 * k, uint32_t(h.armyHigh[k]));
            }
            Put32(e + 0x40, uint32_t(uintptr_t(names[size_t(i)].c_str())));
        }
        for (int c = 0; c < kHeroClassCount; ++c) {
            HeroClassInfo& h = ourClasses[size_t(c)];
            static const float kAggr[] = {0.0f, 1.0f, 0.75f, 1.25f, 1e30f, -2.5f, 3.4e38f};
            h.aggression = r() % 3 == 0 ? kAggr[r() % 7] : float(r() % 2000) / 1000.0f;
            if (r() % 40 == 0) h.aggression = std::numeric_limits<float>::infinity();
            for (uint8_t& p : h.primaryStart) p = uint8_t(r() % 4 == 0 ? r() : r() % 6);
            uint8_t* e = &classes[size_t(c) * 0x40];
            std::memcpy(e + 8, &h.aggression, 4);
            std::memcpy(e + 0x0c, h.primaryStart, 4);
        }
        for (int i = 0; i < kHeroCount; ++i) {
            HeroSpecialty& p = ourSpecs[size_t(i)];
            p.type = int32_t(r() % 3);
            static const int32_t kSkills[] = {2, 5, 24, 0, 13};
            static const int32_t kCreaturesSpecial[] = {0x92, 0x70, 0x71, 0x72, 0x73};
            p.bonusId = p.type == 0 ? kSkills[r() % 5]
                                    : int32_t(r() % 4 == 0 ? kCreaturesSpecial[r() % 5] : r() % kCreatureCount);
            Put32(&specs[size_t(i) * 0x28], uint32_t(p.type));
            Put32(&specs[size_t(i) * 0x28 + 4], uint32_t(p.bonusId));
        }
        for (int i = 0; i < kCreatureCount; ++i) {
            CreatureInfo& c = ourCreatures[size_t(i)];
            if (r() % 3 == 0) {
                c.town = int32_t(r() % 10) - 1;
                c.level = c.town == 8 && r() % 4 == 0 ? -1 : int32_t(r() % 7);
            }
            c.speed = int32_t(r() % 26);
            uint8_t* e = &creatures[size_t(i) * 0x74];
            Put32(e, uint32_t(c.town));
            Put32(e + 4, uint32_t(c.level));
            Put32(e + 0x50, uint32_t(c.speed));
        }
        for (int32_t& v : movement.land) v = int32_t(1000 + r() % 1500);
        for (int32_t& v : movement.sea) v = int32_t(1000 + r() % 1500);
        for (int32_t& v : movement.bonus) v = int32_t(r() % 1000);
        std::memcpy(savedMovement, At<void>(hs::kMoveLand), 21 * 4);
        std::memcpy(savedMovement + 21 * 4, At<void>(hs::kMoveSea), 4 * 4);
        for (int k = 0; k < 6; ++k) std::memcpy(savedMovement + 25 * 4 + 4 * k, At<void>(hs::kMoveBonus[k]), 4);
        std::memcpy(At<void>(hs::kMoveLand), movement.land, sizeof movement.land);
        std::memcpy(At<void>(hs::kMoveSea), movement.sea, sizeof movement.sea);
        for (int k = 0; k < 6; ++k) std::memcpy(At<void>(hs::kMoveBonus[k]), &movement.bonus[k], 4);
    }
    ~SyntheticTables() {
        std::memcpy(At<void>(hs::kMoveLand), savedMovement, 21 * 4);
        std::memcpy(At<void>(hs::kMoveSea), savedMovement + 21 * 4, 4 * 4);
        for (int k = 0; k < 6; ++k) std::memcpy(At<void>(hs::kMoveBonus[k]), savedMovement + 25 * 4 + 4 * k, 4);
    }
    HeroTables Tables(const HeroTables& real) const {
        HeroTables t = real;
        t.heroes = &ourHeroes;
        t.classes = &ourClasses;
        t.specialties = &ourSpecs;
        t.creatures = &ourCreatures;
        t.movement = &movement;
        return t;
    }
};

// Random artifact tables (positions, combinations with distinct ids whose parts point back, spell flags, slot
// positions) in the image's layout and ours. A combination artifact is never a part, so isWieldingArtifact ends.
struct SyntheticArtifacts {
    std::vector<uint8_t> arts, slots, combos;
    std::vector<ArtifactInfo> ourArts;
    std::vector<ArtifactSlot> ourSlots;
    std::vector<CombinationArtifact> ourCombos;

    SyntheticArtifacts(std::mt19937& r, const HeroStand& s)
        : ourArts(s.db.artifacts), ourSlots(s.db.artifactSlots), ourCombos(kCombinationArtifactCount) {
        const uint8_t* realArts = Ptr(At<uint8_t>(hs::kArtifactsPtr));
        arts.assign(realArts, realArts + kArtifactCount * 0x20);
        const uint8_t* realSlots = Ptr(At<uint8_t>(hs::kArtSlotsPtr));
        slots.assign(realSlots, realSlots + kArtifactSlotCount * 8);
        combos.assign(kCombinationArtifactCount * 0x18, 0);
        for (ArtifactInfo& a : ourArts) {
            a.position = int32_t(r() % kArtifactPositionCount);
            a.comboIndex = -1;
            a.partOfCombo = -1;
            a.grantsSpells = uint8_t(r() % 4 == 0);
        }
        std::vector<int> ids(kArtifactCount);
        for (int i = 0; i < kArtifactCount; ++i) ids[size_t(i)] = i;
        std::shuffle(ids.begin(), ids.end(), r);
        for (int c = 0; c < kCombinationArtifactCount; ++c) {
            CombinationArtifact& combo = ourCombos[size_t(c)];
            combo.id = ids[size_t(c)];
            ourArts[size_t(combo.id)].comboIndex = c;
            std::memset(combo.parts, 0, sizeof combo.parts);
            for (int n = int(1 + r() % 6); n > 0; --n) {
                const int part = ids[size_t(kCombinationArtifactCount + r() % (kArtifactCount - kCombinationArtifactCount))];
                combo.parts[part >> 5] |= 1u << (part & 31);
                if (r() % 4) ourArts[size_t(part)].partOfCombo = c;
            }
            Put32(&combos[size_t(c) * 0x18], uint32_t(combo.id));
            std::memcpy(&combos[size_t(c) * 0x18 + 4], combo.parts, 20);
        }
        for (int i = 0; i < kArtifactCount; ++i) {
            uint8_t* e = &arts[size_t(i) * 0x20];
            Put32(e + 8, uint32_t(ourArts[size_t(i)].position));
            Put32(e + 0x14, uint32_t(ourArts[size_t(i)].comboIndex));
            Put32(e + 0x18, uint32_t(ourArts[size_t(i)].partOfCombo));
            e[0x1d] = ourArts[size_t(i)].grantsSpells;
        }
        for (int k = 0; k < kArtifactSlotCount; ++k) {
            if (r() % 3 == 0) ourSlots[size_t(k)].position = int32_t(r() % kArtifactPositionCount);
            Put32(&slots[size_t(k) * 8 + 4], uint32_t(ourSlots[size_t(k)].position));
        }
    }
    HeroTables Tables(const HeroTables& real) const {
        HeroTables t = real;
        t.artifacts = &ourArts;
        t.artifactSlots = &ourSlots;
        t.combinations = ourCombos.data();
        return t;
    }
};
}  // namespace herotest

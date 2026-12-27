// Diff tests of the trait tables (h3/game/adventure_data.h, artifacts.h, combat_data.h, creatures.h, heroes.h,
// spells.h, town_data.h): our loader against the game's loader, which writes into the image's tables. Each table is a
// Check* function: load ours, call the game's loader, compare. It is called by the test on the installed data and by the
// synthetic test (ENG: the "file from disk" branch — random cells and short tables).
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "difftest/ref_image.h"
#include "h3/game/adventure_data.h"
#include "h3/game/artifacts.h"
#include "h3/game/combat_data.h"
#include "h3/game/creatures.h"
#include "h3/game/heroes.h"
#include "h3/game/spells.h"
#include "h3/game/town_data.h"
#include "h3/mod/sodsp_fusion.h"
#include "h3/res/loader.h"
#include "test.h"

using namespace h3::res;

namespace {
namespace a {
constexpr ref::Addr kSetDataPrefixEng = {0x55a800, 0};         // fastcall(path): "file from disk" prefix (English)
constexpr ref::Addr kArtMasksCtor = {0x44c8d0, 0x44d180};     // cdecl(): static ctor g_artifactSlotMasks
constexpr ref::Addr kArtCombosCtor = {0x44c630, 0x44cee0};    // cdecl(): static ctor g_combinationArtifactTable
constexpr ref::Addr kArtMasks = {0x6938e8, 0x692908};         // 15 x u32
constexpr ref::Addr kArtCombos = {0x693938, 0x692958};        // 12 x 0x18
constexpr ref::Addr kInitArtifacts = {0x44ca20, 0x44d2d0};    // fastcall() -> u8: InitializeArtifactTraitsTable
constexpr ref::Addr kArtTable = {0x693a58, 0x692a78};         // 144 x 0x20
constexpr ref::Addr kArtSlots = {0x694c58, 0x693c78};         // 19 x 8
constexpr ref::Addr kInitSpecs = {0x4d7410, 0x4d7120};        // initializeHeroSpecificAbilitiesTable
constexpr ref::Addr kSpecTable = {0x678420, 0x677440};        // 156 x 0x28
constexpr ref::Addr kInitWalls = {0x462570, 0x462b20};        // combatManager::loadWallTraitsTable
constexpr ref::Addr kWallTable = {0x66d848, 0x66c868};        // 162 x 0x24
constexpr ref::Addr kInitBallistics = {0x4d74b0, 0x4d71c0};   // initializeBallisticsTable (+ movement.txt)
constexpr ref::Addr kBallistics = {0x698aa8, 0x697ac8};       // 4 x 8
constexpr ref::Addr kMoveLand = {0x698ae8, 0x697b08};         // 21 x i32
constexpr ref::Addr kMoveSea = {0x698b3c, 0x697b5c};          // 4 x i32
constexpr ref::Addr kInitBuildings = {0x5c18c0, 0x5c1ca0};    // town::initializeBuildingCostsTables
constexpr ref::Addr kBldSpecial = {0x6a8344, 0x6a7384};       // 81 x 0x1c
constexpr ref::Addr kBldGeneral = {0x6a8160, 0x6a71a0};       // 17 x 0x1c
constexpr ref::Addr kBldDwelling = {0x6a9880, 0x6a88c0};      // 126 x 0x1c
constexpr ref::Addr kInitAnims = {0x50ca00, 0x50c6d0};        // initializeCreatureAnimationTraitsTable
constexpr ref::Addr kAnimTable = {0x699930, 0x698958};        // 150 x 0x54 (149 are filled)
constexpr ref::Addr kInitBanks = {0x47a460, 0x47aae0};        // initializeCreatureBankTraits
constexpr ref::Addr kBankTable = {0x695088, 0x6940a8};        // 11 x 0x190
constexpr ref::Addr kInitObjTypes = {0x41b6b0, 0x41b5c0};     // fastcall() -> void: InitializeAdvObjectTypeTraitsTable
constexpr ref::Addr kObjTypeTable = {0x6916e8, 0x690708};     // 232 x 0x10
constexpr ref::Addr kInitSpells = {0x59e390, 0x59e520};       // fastcall() -> u8: InitializeSpellTraitsTable
constexpr ref::Addr kSpellTable = {0x6854a0, 0x6844c0};       // 81 x 0x88
constexpr ref::Addr kInitSkills = {0x4e6bc0, 0x4e68a0};       // InitializeSSkillTraitsTable
constexpr ref::Addr kSkillTable = {0x698d88, 0x698020};       // 28 x 0x10
constexpr ref::Addr kInitHeroes = {0x4e6850, 0x4e6530};       // InitializeHeroTraitsTable
constexpr ref::Addr kHeroTable = {0x679dd0, 0x678df0};        // 156 x 0x5c
constexpr ref::Addr kInitClasses = {0x4e69d0, 0x4e66b0};      // InitializeHeroClassTraitsTable
constexpr ref::Addr kClassTable = {0x67d868, 0x67c888};       // 18 x 0x40
}  // namespace a

bool Eng() { return ref::CurrentBuild() != ref::Build::Rus; }

// Game data for both sides: our LodSet and the installed exe; the image gets its LODs and resource manager (mode 3).
struct GameData {
    LodSet set;
    ExeImage exe;
    ResourceCache cache;
    ResourceContext ctx;
    bool ok = false;

    GameData() {
        const std::string dataDir = test::OriginalDir() + "/Data";
        set.Open(dataDir);
        if (!set.Lod(0).IsOpen()) return;
        if (!exe.Open(ref::ExePath())) return;
        ref::InitRefLods(dataDir);
        ref::InitRefResourceManager();
        ref::SetRefMode(3);  // the installed game
        ctx.cache = &cache;
        ctx.lods = &set;
        ctx.mode = 3;
        ok = true;
    }
    // Our table: load the TXT, hand it to the loader, release it.
    template <class F>
    bool WithTable(const char* name, F&& load) {
        TextTableResource* t = LoadTextTable(ctx, name);
        if (!t) return false;
        const bool r = load(t->table);
        cache.Release(t);
        return r;
    }
};

uint32_t U32(const uint8_t* e, int off) {
    uint32_t v;
    std::memcpy(&v, e + off, 4);
    return v;
}
std::string Str(const uint8_t* e, int off) {
    const char* p = reinterpret_cast<const char*>(uintptr_t(U32(e, off)));
    return p ? p : "";
}
const uint8_t* RefTable(uint32_t va) { return reinterpret_cast<const uint8_t*>(uintptr_t(va)); }

void* RefCached(const char* key) {
    for (const ref::RefCacheEntry& e : ref::RefCacheItems())
        if (_stricmp(e.key.c_str(), key) == 0) return e.item;
    return nullptr;
}
bool InRefCache(const char* key) { return RefCached(key) != nullptr; }
// The image cache entry's reference count (item + 0x18), -1 when the key is not cached.
int32_t RefRefs(const char* key) {
    const void* item = RefCached(key);
    if (!item) return -1;
    int32_t refs = 0;
    std::memcpy(&refs, static_cast<const uint8_t*>(item) + 0x18, 4);
    return refs;
}
// Evict a resource from the image's cache: release it (vtable slot 1, ref--) until it is gone.
void RefPurge(const char* key) {
    for (int guard = 0; guard < 100; ++guard) {
        void* item = RefCached(key);
        if (!item) return;
        ref::CallThis<void>((*reinterpret_cast<uint32_t* const*>(item))[1], item);
    }
}

// Result of comparing one table: what the loaders returned and how many entries mismatched (only if both succeeded).
struct Outcome {
    bool ours = false, theirs = false;
    int bad = 0;
    std::string info;
};
void Mismatch(Outcome& o, const std::string& what) {
    if (o.bad++ < 5) test::Fail(__FILE__, __LINE__, what);
}
std::string Fmt(const char* f, ...) {
    char buf[512];
    va_list ap;
    va_start(ap, f);
    std::vsnprintf(buf, sizeof(buf), f, ap);
    va_end(ap);
    return buf;
}

Outcome CheckArtifacts(GameData& g) {
    Outcome o;
    // Static constructors of the masks and combination artifacts (in the test stand _cinit runs only __xi), then
    // a check of the constants.
    ref::CallCdecl<void>(a::kArtMasksCtor);
    ref::CallCdecl<void>(a::kArtCombosCtor);
    const uint8_t* masks = RefTable(a::kArtMasks);
    for (int j = 0; j < h3::game::kArtifactPositionCount; ++j)
        if (U32(masks, 4 * j) != h3::game::kArtifactSlotMasks[j]) Mismatch(o, "mask " + std::to_string(j));
    const uint8_t* combos = RefTable(a::kArtCombos);
    for (int k = 0; k < h3::game::kCombinationArtifactCount; ++k) {
        const h3::game::CombinationArtifact& c = h3::game::kCombinationArtifacts[k];
        bool same = int32_t(U32(combos, 0x18 * k)) == c.id;
        for (int w = 0; w < 5; ++w) same = same && U32(combos, 0x18 * k + 4 + 4 * w) == c.parts[w];
        if (!same) Mismatch(o, "combination " + std::to_string(k));
    }
    h3::game::ArtifactExeData data;
    if (!Eng()) data = {0x63a920, 0x63a96c, 0x63a978};
    ref::ToBuild(data);
    std::vector<h3::game::ArtifactInfo> mine;
    std::vector<h3::game::ArtifactSlot> slots;
    TextTableResource* traits = LoadTextTable(g.ctx, "artraits.txt");
    TextTableResource* slotsTxt = LoadTextTable(g.ctx, "artslots.txt");
    o.ours = h3::game::LoadArtifactTables(g.exe, data, traits ? &traits->table : nullptr, slotsTxt ? &slotsTxt->table : nullptr,
                                          mine, slots);
    if (traits) g.cache.Release(traits);
    if (slotsTxt) g.cache.Release(slotsTxt);
    o.theirs = ref::CallFast<uint8_t>(a::kInitArtifacts) != 0;
    if (!o.ours || !o.theirs) return o;
    for (int i = 0; i < h3::game::kArtifactCount; ++i) {
        const uint8_t* e = RefTable(a::kArtTable) + i * 0x20;
        const h3::game::ArtifactInfo& r = mine[i];
        if (!(Str(e, 0) == r.name && int32_t(U32(e, 4)) == r.cost && int32_t(U32(e, 8)) == r.position &&
              int32_t(U32(e, 0xc)) == r.artClass && Str(e, 0x10) == r.description && int32_t(U32(e, 0x14)) == r.comboIndex &&
              int32_t(U32(e, 0x18)) == r.partOfCombo && e[0x1c] == r.disabled && e[0x1d] == r.grantsSpells))
            Mismatch(o, "artifact " + std::to_string(i) + " " + r.name);
    }
    for (int i = 0; i < h3::game::kArtifactSlotCount; ++i) {
        const uint8_t* e = RefTable(a::kArtSlots) + i * 8;
        if (Str(e, 0) != slots[i].name || int32_t(U32(e, 4)) != slots[i].position) Mismatch(o, "slot " + std::to_string(i));
    }
    o.info = Fmt("%zu artifacts and %zu slots (#129 cost %d, position %d; slot 18 -> %d)", mine.size(), slots.size(),
                 mine[129].cost, mine[129].position, slots[18].position);
    return o;
}

Outcome CheckHeroSpecialties(GameData& g) {
    Outcome o;
    std::vector<h3::game::HeroSpecialty> mine;
    o.ours = g.WithTable("HeroSpec.txt", [&](const TextTable& t) { return h3::game::LoadHeroSpecialtyTable(g.exe, a::kSpecTable, t, mine); });
    o.theirs = ref::CallFast<uint8_t>(a::kInitSpecs) != 0;
    if (!o.ours || !o.theirs) return o;
    for (int i = 0; i < h3::game::kHeroCount; ++i) {
        const uint8_t* e = RefTable(a::kSpecTable) + i * 0x28;
        const h3::game::HeroSpecialty& s = mine[i];
        const int32_t ints[] = {s.type, s.bonusId, s.attackBonus, s.defenseBonus, s.damageBonus, s.upgrade2, s.upgradeTo};
        bool same = Str(e, 0x1c) == s.shortName && Str(e, 0x20) == s.fullName && Str(e, 0x24) == s.description;
        for (int k = 0; k < 7; ++k) same = same && int32_t(U32(e, 4 * k)) == ints[k];
        if (!same) Mismatch(o, "specialty " + std::to_string(i) + " " + s.shortName);
    }
    o.info = Fmt("%zu specialties (#0 type %d, '%s')", mine.size(), mine[0].type, mine[0].shortName.c_str());
    return o;
}

Outcome CheckWalls(GameData& g) {
    Outcome o;
    std::vector<h3::game::WallSection> mine;
    o.ours = g.WithTable("walls.txt", [&](const TextTable& t) { return h3::game::LoadWallTable(g.exe, a::kWallTable, t, mine); });
    o.theirs = ref::CallFast<uint8_t>(a::kInitWalls) != 0;
    if (!o.ours || !o.theirs) return o;
    for (size_t i = 0; i < mine.size(); ++i) {
        const uint8_t* e = RefTable(a::kWallTable) + i * 0x24;
        const h3::game::WallSection& w = mine[i];
        auto i16 = [&](int off) { int16_t v; std::memcpy(&v, e + off, 2); return v; };
        bool same = i16(0) == w.x && i16(2) == w.y && i16(4) == w.hex && Str(e, 0x1c) == w.name && i16(0x20) == w.hitPoints;
        for (int k = 0; k < 5; ++k) same = same && Str(e, 8 + 4 * k) == w.images[k];
        if (!same) Mismatch(o, "wall section " + std::to_string(i) + " " + w.name);
    }
    o.info = Fmt("%zu wall sections (#0 %s, HP %d)", mine.size(), mine[0].images[0].c_str(), mine[0].hitPoints);
    return o;
}

Outcome CheckBallisticsMovement(GameData& g) {
    Outcome o;
    std::vector<h3::game::BallisticsLevel> ball;
    h3::game::MovementTable move;
    // As in the original: movement.txt is read only if ballist.txt was accepted.
    o.ours = g.WithTable("ballist.txt", [&](const TextTable& t) { return h3::game::LoadBallisticsTable(t, ball); }) &&
             g.WithTable("movement.txt", [&](const TextTable& t) { return h3::game::LoadMovementTable(t, move); });
    o.theirs = ref::CallFast<uint8_t>(a::kInitBallistics) != 0;
    if (!o.ours || !o.theirs) return o;
    for (size_t l = 0; l < ball.size(); ++l) {
        const h3::game::BallisticsLevel& b = ball[l];
        const uint8_t v[8] = {b.keep, b.tower, b.gate, b.wall, b.shots, b.noDamage, b.oneDamage, b.twoDamage};
        if (std::memcmp(RefTable(a::kBallistics) + l * 8, v, 8) != 0) Mismatch(o, "ballistics, level " + std::to_string(l));
    }
    for (int k = 0; k < 21; ++k)
        if (int32_t(U32(RefTable(a::kMoveLand), 4 * k)) != move.land[k]) Mismatch(o, "land " + std::to_string(k));
    for (int k = 0; k < 4; ++k)
        if (int32_t(U32(RefTable(a::kMoveSea), 4 * k)) != move.sea[k]) Mismatch(o, "sea " + std::to_string(k));
    static const uint32_t kBonusEng[6] = {0x698b4c, 0x698b50, 0x698b54, 0x698b58, 0x698ae4, 0x698b5c};
    static const uint32_t kBonusRus[6] = {0x697b6c, 0x697b70, 0x697b74, 0x697b78, 0x697b04, 0x697b7c};
    for (int k = 0; k < 6; ++k)
        if (int32_t(U32(RefTable(uint32_t(ref::Addr{kBonusEng[k], kBonusRus[k]})), 0)) != move.bonus[k]) Mismatch(o, "bonus " + std::to_string(k));
    o.info = Fmt("ballistics %zu levels (expert: wall %d%%), movement: speed 0 -> %d, 20 -> %d, sea %d, bonus #0 %d",
                 ball.size(), ball[3].wall, move.land[0], move.land[20], move.sea[0], move.bonus[0]);
    return o;
}

Outcome CheckBuildingCosts(GameData& g) {
    Outcome o;
    h3::game::BuildingCosts mine;
    o.ours = g.WithTable("building.txt", [&](const TextTable& t) { return h3::game::LoadBuildingCosts(t, mine); });
    o.theirs = ref::CallFast<uint8_t>(a::kInitBuildings) != 0;
    if (!o.ours || !o.theirs) return o;
    auto cmp = [&](uint32_t va, const h3::game::ResourceCost& r, const char* what, int i) {
        if (std::memcmp(RefTable(va), r.r, sizeof(r.r)) != 0) Mismatch(o, std::string(what) + " " + std::to_string(i));
    };
    for (int t = 0; t < h3::game::kTownTypeCount; ++t) {
        for (int k = 0; k < 9; ++k) cmp(a::kBldSpecial + uint32_t(9 * t + k) * 0x1c, mine.special[t][k], "special", 9 * t + k);
        for (int k = 0; k < 14; ++k) cmp(a::kBldDwelling + uint32_t(14 * t + k) * 0x1c, mine.dwelling[t][k], "dwelling", 14 * t + k);
    }
    for (int k = 0; k < 17; ++k) cmp(a::kBldGeneral + uint32_t(k) * 0x1c, mine.general[k], "general", k);
    o.info = Fmt("81 + 17 + 126 buildings (general #0: gold %d, wood %d)", mine.general[0].r[6], mine.general[0].r[0]);
    return o;
}

Outcome CheckCreatureAnimations(GameData& g) {
    Outcome o;
    std::vector<h3::game::CreatureAnimation> mine;
    o.ours = g.WithTable("cranim.txt", [&](const TextTable& t) { return h3::game::LoadCreatureAnimationTable(t, mine); });
    o.theirs = ref::CallFast<uint8_t>(a::kInitAnims) != 0;
    if (!o.ours || !o.theirs) return o;
    for (size_t i = 0; i < mine.size(); ++i) {
        const uint8_t* e = RefTable(a::kAnimTable) + i * 0x54;
        const h3::game::CreatureAnimation& c = mine[i];
        const int32_t ints[] = {c.troopCountOffset, c.attackClimaxFrame, c.timeBetweenFidgets, c.walkAnimationTime,
                                c.attackAnimationTime, c.flightAnimationDistance};
        bool same = std::memcmp(e, c.missileOffset, 12) == 0 && std::memcmp(e + 0x0c, c.missileFrameAngles, 48) == 0;
        for (int k = 0; k < 6; ++k) same = same && int32_t(U32(e, 0x3c + 4 * k)) == ints[k];
        if (!same) Mismatch(o, "creature animation " + std::to_string(i));
    }
    // Creature 149 has no entry: zeros remain in the image.
    const uint8_t* last = RefTable(a::kAnimTable) + h3::game::kCreatureAnimationCount * 0x54;
    for (int k = 0; k < 0x54; ++k)
        if (last[k]) Mismatch(o, "entry 149 is not zero");
    o.info = Fmt("%zu animations (#0: fidgets %d, walk %d, attack %d, flight %d, angle #0 %g)", mine.size(),
                 mine[0].timeBetweenFidgets, mine[0].walkAnimationTime, mine[0].attackAnimationTime,
                 mine[0].flightAnimationDistance, double(mine[0].missileFrameAngles[0]));
    return o;
}

Outcome CheckCreatureBanks(GameData& g) {
    Outcome o;
    h3::game::CreatureBankExeData data;
    if (!Eng()) data = {0x66f2c0, 0x66f39c};
    ref::ToBuild(data);
    std::vector<h3::game::CreatureBankSetup> mine;
    o.ours = g.WithTable("crbanks.txt", [&](const TextTable& t) { return h3::game::LoadCreatureBankTable(g.exe, data, t, mine); });
    o.theirs = ref::CallFast<uint8_t>(a::kInitBanks) != 0;
    if (!o.ours || !o.theirs) return o;
    for (size_t b = 0; b < mine.size(); ++b) {
        const uint8_t* e = RefTable(a::kBankTable) + b * 0x190;
        // VC6 std::string: +4 pointer, +8 length (in BSS without a constructor — zeros, assignment allocates memory).
        const char* p = reinterpret_cast<const char*>(uintptr_t(U32(e, 4)));
        bool same = std::string(p ? p : "", p ? U32(e, 8) : 0) == mine[b].name;
        for (int l = 0; l < 4; ++l) {
            const uint8_t* s = e + 0x10 + 0x60 * l;
            const h3::game::CreatureBankState& m = mine[b].states[l];
            for (int k = 0; k < 7; ++k)
                same = same && int32_t(U32(s, 4 * k)) == m.guardType[k] && int32_t(U32(s, 0x1c + 4 * k)) == m.guardCount[k] &&
                       int32_t(U32(s, 0x38 + 4 * k)) == m.resources[k];
            same = same && int32_t(U32(s, 0x54)) == m.rewardType && s[0x58] == m.rewardCount && s[0x59] == m.chance &&
                   s[0x5a] == m.upgradeChance && std::memcmp(s + 0x5b, m.artifacts, 4) == 0;
        }
        if (!same) Mismatch(o, "bank " + std::to_string(b) + " " + mine[b].name);
    }
    o.info = Fmt("%zu banks (#0 '%s': guards %d x%d, chance %d%%)", mine.size(), mine[0].name.c_str(), mine[0].states[0].guardType[0],
                 mine[0].states[0].guardCount[0], mine[0].states[0].chance);
    return o;
}

Outcome CheckObjectTypes(GameData& g) {
    Outcome o;
    h3::game::ObjectTypeExeData data;
    if (!Eng())
        for (uint32_t* v : {&data.idPairs, &data.idPairsEnd, &data.decor, &data.decorEnd, &data.canBeRemoved, &data.canBeRemovedEnd,
                            &data.cannotEnter, &data.cannotEnterEnd, &data.exitTop, &data.exitTopEnd})
            *v -= 0x1020;
    ref::ToBuild(data);
    std::vector<h3::game::ObjectTypeTraits> mine;
    TextFileResource* names = LoadTextFileCached(g.ctx, "objnames.txt");
    o.ours = h3::game::LoadObjectTypeTable(g.exe, data, names ? &names->text : nullptr, mine);
    if (names) g.cache.Release(names);
    ref::CallFast<void>(a::kInitObjTypes);  // no result; without the file — an exception (not tested)
    o.theirs = true;
    if (!o.ours) return o;
    int decor = 0;
    for (size_t i = 0; i < mine.size(); ++i) {
        const uint8_t* e = RefTable(a::kObjTypeTable) + i * 0x10;
        const h3::game::ObjectTypeTraits& t = mine[i];
        // (HeroFusion writes the byte of a type in the table itself; ours asks where it is read.)
        const bool cannotEnter = h3::mod::BlocksLanding(int32_t(i), t.cannotEnter);
        if (!(e[0] == uint8_t(cannotEnter) && e[1] == t.exitTop && e[2] == t.canBeRemoved && Str(e, 4) == t.name &&
              int32_t(U32(e, 8)) == t.id && e[0xc] == t.decor))
            Mismatch(o, "object type " + std::to_string(i) + " " + t.name);
        decor += t.decor;
    }
    o.info = Fmt("%zu object types (#5 '%s', decorative %d)", mine.size(), mine[5].name.c_str(), decor);
    return o;
}

Outcome CheckSpells(GameData& g) {
    Outcome o;
    std::vector<h3::game::SpellInfo> mine;
    o.ours = g.WithTable("sptraits.txt", [&](const TextTable& t) { return h3::game::LoadSpellTable(g.exe, a::kSpellTable, t, mine); });
    o.theirs = ref::CallFast<uint8_t>(a::kInitSpells) != 0;
    if (!o.ours || !o.theirs) return o;
    for (int i = 0; i < h3::game::kSpellCount; ++i) {
        const uint8_t* e = RefTable(a::kSpellTable) + i * 0x88;
        const h3::game::SpellInfo& s = mine[i];
        bool same = int32_t(U32(e, 0)) == s.target && Str(e, 4) == s.soundName && int32_t(U32(e, 8)) == s.animation &&
                    U32(e, 0x0c) == s.flags && Str(e, 0x10) == s.name && Str(e, 0x14) == s.shortName &&
                    int32_t(U32(e, 0x18)) == s.level && U32(e, 0x1c) == s.school && int32_t(U32(e, 0x30)) == s.power;
        for (int k = 0; k < 4; ++k)
            same = same && int32_t(U32(e, 0x20 + 4 * k)) == s.cost[k] && int32_t(U32(e, 0x34 + 4 * k)) == s.effect[k] &&
                   int32_t(U32(e, 0x68 + 4 * k)) == s.aiValue[k] && Str(e, 0x78 + 4 * k) == s.description[k];
        for (int k = 0; k < 9; ++k) same = same && int32_t(U32(e, 0x44 + 4 * k)) == s.chance[k];
        if (!same) Mismatch(o, "spell " + std::to_string(i) + " " + s.name);
    }
    o.info = Fmt("%zu spells (#0 '%s', school %u, sound %s)", mine.size(), mine[0].name.c_str(), mine[0].school,
                 mine[0].soundName.c_str());
    return o;
}

Outcome CheckSecondarySkills(GameData& g) {
    Outcome o;
    std::vector<h3::game::SecondarySkillText> mine;
    o.ours = g.WithTable("sstraits.txt", [&](const TextTable& t) { return h3::game::LoadSecondarySkillTable(t, mine); });
    o.theirs = ref::CallFast<uint8_t>(a::kInitSkills) != 0;
    if (!o.ours || !o.theirs) return o;
    for (int i = 0; i < h3::game::kSecondarySkillCount; ++i) {
        const uint8_t* e = RefTable(a::kSkillTable) + i * 0x10;
        bool same = Str(e, 0) == mine[i].name;
        for (int k = 0; k < 3; ++k) same = same && Str(e, 4 + 4 * k) == mine[i].description[k];
        if (!same) Mismatch(o, "skill " + std::to_string(i) + " " + mine[i].name);
    }
    o.info = Fmt("%zu skills (#0 '%s')", mine.size(), mine[0].name.c_str());
    return o;
}

Outcome CheckHeroes(GameData& g) {
    Outcome o;
    std::vector<h3::game::HeroInfo> mine;
    o.ours = g.WithTable("hotraits.txt", [&](const TextTable& t) { return h3::game::LoadHeroTable(g.exe, a::kHeroTable, t, mine); });
    o.theirs = ref::CallFast<uint8_t>(a::kInitHeroes) != 0;
    if (!o.ours || !o.theirs) return o;
    for (int i = 0; i < h3::game::kHeroCount; ++i) {
        const uint8_t* e = RefTable(a::kHeroTable) + i * 0x5c;
        const h3::game::HeroInfo& h = mine[i];
        bool same = int32_t(U32(e, 0)) == h.female && int32_t(U32(e, 4)) == h.race && int32_t(U32(e, 8)) == h.heroClass &&
                    e[0x1c] == h.hasSpellbook && int32_t(U32(e, 0x20)) == h.startingSpell && Str(e, 0x30) == h.smallPortrait &&
                    Str(e, 0x34) == h.largePortrait && e[0x38] == h.roe && e[0x39] == h.expansion && e[0x3a] == h.campaign &&
                    int32_t(U32(e, 0x3c)) == h.unk3c && Str(e, 0x40) == h.name;
        for (int k = 0; k < 2; ++k)
            for (int j = 0; j < 2; ++j) same = same && int32_t(U32(e, 0x0c + 8 * k + 4 * j)) == h.skill[k][j];
        for (int k = 0; k < 3; ++k)
            same = same && int32_t(U32(e, 0x24 + 4 * k)) == h.armyType[k] && int32_t(U32(e, 0x44 + 8 * k)) == h.armyLow[k] &&
                   int32_t(U32(e, 0x48 + 8 * k)) == h.armyHigh[k];
        if (!same) Mismatch(o, "hero " + std::to_string(i) + " " + h.name);
    }
    o.info = Fmt("%zu heroes (#0 '%s', portrait %s, troop 1: %d..%d)", mine.size(), mine[0].name.c_str(),
                 mine[0].largePortrait.c_str(), mine[0].armyLow[0], mine[0].armyHigh[0]);
    return o;
}

Outcome CheckHeroClasses(GameData& g) {
    Outcome o;
    std::vector<h3::game::HeroClassInfo> mine;
    o.ours = g.WithTable("hctraits.txt", [&](const TextTable& t) { return h3::game::LoadHeroClassTable(g.exe, a::kClassTable, t, mine); });
    o.theirs = ref::CallFast<uint8_t>(a::kInitClasses) != 0;
    if (!o.ours || !o.theirs) return o;
    for (int i = 0; i < h3::game::kHeroClassCount; ++i) {
        const uint8_t* e = RefTable(a::kClassTable) + i * 0x40;
        const h3::game::HeroClassInfo& c = mine[i];
        if (!(int32_t(U32(e, 0)) == c.town && Str(e, 4) == c.name && std::memcmp(e + 8, &c.aggression, 4) == 0 &&
              std::memcmp(e + 0x0c, c.primaryStart, 4) == 0 && std::memcmp(e + 0x10, c.primaryLow, 4) == 0 &&
              std::memcmp(e + 0x14, c.primaryHigh, 4) == 0 && std::memcmp(e + 0x18, c.secondaryChance, 28) == 0 &&
              std::memcmp(e + 0x34, c.tavernChance, 9) == 0))
            Mismatch(o, "class " + std::to_string(i) + " " + c.name);
    }
    o.info = Fmt("%zu classes (#0 '%s', aggression %g, #1 %g)", mine.size(), mine[0].name.c_str(), double(mine[0].aggression),
                 double(mine[1].aggression));
    return o;
}

// Test on the installed data: both loaders succeed, entries match, the table left the image's cache (or stayed — for
// specialties and walls).
void RunReal(Outcome (*check)(GameData&), std::initializer_list<const char*> released, const char* kept = nullptr) {
    GameData g;
    if (!g.ok) SKIP("no game data");
    // The loaders release what they took: the image's cache holds each released key as before the check (an earlier
    // test in the same process may have left objnames.txt cached with its own references; a fresh process has none,
    // and then the key must be gone).
    std::vector<int32_t> refsBefore;
    for (const char* key : released) refsBefore.push_back(RefRefs(key));
    const Outcome o = check(g);
    CHECK(o.ours);
    CHECK(o.theirs);
    size_t k = 0;
    for (const char* key : released) CHECK_EQ(RefRefs(key), refsBefore[k++]);
    if (kept) CHECK(InRefCache(kept));
    if (!o.info.empty()) std::printf("  compared %s\n", o.info.c_str());
    CHECK_EQ(o.bad, 0);
}
}  // namespace

TEST(Diff_Artifacts) { RunReal(CheckArtifacts, {"artraits.txt", "artslots.txt"}); }
TEST(Diff_HeroSpecialties) { RunReal(CheckHeroSpecialties, {}, "HeroSpec.txt"); }  // the texts point into table cells
TEST(Diff_Walls) { RunReal(CheckWalls, {}, "walls.txt"); }                         // on success the table stays cached
TEST(Diff_BallisticsMovement) { RunReal(CheckBallisticsMovement, {"ballist.txt", "movement.txt"}); }
TEST(Diff_BuildingCosts) { RunReal(CheckBuildingCosts, {"building.txt"}); }
TEST(Diff_CreatureAnimations) { RunReal(CheckCreatureAnimations, {"cranim.txt"}); }
TEST(Diff_CreatureBanks) { RunReal(CheckCreatureBanks, {"crbanks.txt"}); }
TEST(Diff_ObjectTypes) { RunReal(CheckObjectTypes, {"objnames.txt"}); }
TEST(Diff_Spells) { RunReal(CheckSpells, {"sptraits.txt"}); }
TEST(Diff_SecondarySkills) { RunReal(CheckSecondarySkills, {"sstraits.txt"}); }
TEST(Diff_Heroes) { RunReal(CheckHeroes, {"hotraits.txt"}); }
TEST(Diff_HeroClasses) { RunReal(CheckHeroClasses, {"hctraits.txt"}); }

// ---------------------------------------------------------------------------------------------------------------------
// Synthetic tables (ENG): files in a temporary folder, both loaders take them via the "file from disk" branch.

namespace {
using Rows = std::vector<std::vector<std::string>>;

std::string Join(const Rows& rows) {
    std::string s;
    for (const auto& r : rows) {
        for (size_t c = 0; c < r.size(); ++c) s += (c ? "\t" : "") + r[c];
        s += "\r\n";
    }
    return s;
}

struct Gen {
    std::mt19937 rng;
    explicit Gen(uint32_t seed) : rng(seed) {}
    uint32_t U(uint32_t n) { return rng() % n; }
    // Text without '\t', '\r', '\n' and '"' (quotes are parsed by the shared parser, which is tested separately).
    std::string Text(int maxLen = 12) {
        static const char kAlpha[] = "abcXYZ019 -_.,!?%\xc0\xe0\xff\xa8\xb8";
        std::string s;
        const int n = int(U(uint32_t(maxLen) + 1));
        for (int i = 0; i < n; ++i) s += kAlpha[U(sizeof(kAlpha) - 1)];
        return s;
    }
    std::string Num() {
        static const char* kOdd[] = {"", " ", "abc", "12abc", "+7", "-0", " 42", "0x10", "300", "255", "256", "-1", "-129",
                                     "1e3", "5%", "2147483647", "2147483648", "-2147483649", "99999999999", "\xa0" "5", "007"};
        switch (U(4)) {
        case 0: return kOdd[U(sizeof(kOdd) / sizeof(kOdd[0]))];
        case 1: return std::to_string(int32_t(rng()));
        default: return std::to_string(int(U(2000)) - 100);
        }
    }
    std::string Flag() {
        static const char* kF[] = {"", " ", "x", "X", "-", " x", "0", "\xa0", "yes", "  "};
        return kF[U(sizeof(kF) / sizeof(kF[0]))];
    }
    std::string Float() {
        static const char* kOdd[] = {"1", "0.5", "1,5", "0,8", "1.5", "1e0", "1d0", ".5", "5.", "-0.25", "abc", "", "1e-50",
                                     "1e40", "1e300", "0.1", "3.14159265358979323846", "-7.5e2", "  2.5", "+.75e+1"};
        if (U(3)) return kOdd[U(sizeof(kOdd) / sizeof(kOdd[0]))];
        return std::to_string(int(U(2000)) - 1000) + "." + std::to_string(U(100000));
    }
    // Row from cell generators by a pattern: T text, N number, F float, X flag.
    std::vector<std::string> Row(const char* pattern) {
        std::vector<std::string> r;
        for (const char* p = pattern; *p; ++p) r.push_back(*p == 'T' ? Text() : *p == 'N' ? Num() : *p == 'F' ? Float() : Flag());
        return r;
    }
    Rows Table(size_t rows, const std::string& pattern, size_t headerRows = 0) {
        Rows t;
        for (size_t i = 0; i < rows; ++i) t.push_back(i < headerRows ? Row("TT") : Row(pattern.c_str()));
        return t;
    }
};

// Folder with the files and the "file from disk" prefix for the image and for us; at the end the prefix is reset and
// the folder is deleted.
struct SynthDir {
    std::filesystem::path dir;
    GameData& g;
    explicit SynthDir(GameData& gd) : g(gd) {
        dir = std::filesystem::temp_directory_path() / test::TempName("h3_difftest_traits");
        std::filesystem::remove_all(dir);
        std::filesystem::create_directories(dir);
        const std::string prefix = dir.string() + "\\";
        ref::CallFast<void>(a::kSetDataPrefixEng, prefix.c_str());
        g.ctx.diskPrefix = prefix;
    }
    ~SynthDir() {
        ref::CallFast<void>(a::kSetDataPrefixEng, "");
        g.ctx.diskPrefix.clear();
        std::filesystem::remove_all(dir);
    }
    void Write(const char* name, const std::string& content) {
        std::ofstream f(dir / name, std::ios::binary);
        f.write(content.data(), std::streamsize(content.size()));
    }
};
}  // namespace

TEST(Diff_Traits_Synthetic) {
    if (!Eng()) SKIP("ENG only: the 'file from disk' branch");
    GameData g;
    if (!g.ok) SKIP("no game data");
    // The artifact string pools are allocated once per process, sized by the first call: real data goes first,
    // the synthetic strings are shorter.
    const Outcome first = CheckArtifacts(g);
    CHECK(first.ours && first.theirs);
    int32_t slotBit[19];
    for (int k = 0; k < 19; ++k) std::memcpy(&slotBit[k], g.exe.At(uint32_t(ref::Addr{0x63b940, 0}) + 4u * k, 4), 4);

    static const char* kKeys[] = {"artraits.txt", "artslots.txt", "HeroSpec.txt", "walls.txt", "ballist.txt", "movement.txt",
                                  "building.txt", "cranim.txt", "crbanks.txt", "objnames.txt", "sptraits.txt", "sstraits.txt",
                                  "hotraits.txt", "hctraits.txt"};
    int runs = 0, shortRuns = 0, bad = 0;
    {
        SynthDir d(g);
        Gen gen(77);
        auto run = [&](const char* what, Outcome (*check)(GameData&), bool expectOk) {
            for (const char* k : kKeys) RefPurge(k);
            const Outcome o = check(g);
            ++runs;
            if (!expectOk) ++shortRuns;
            if (o.ours != o.theirs || o.ours != expectOk) {
                test::Fail(__FILE__, __LINE__, std::string(what) + ": result " + std::to_string(o.ours) + " vs " + std::to_string(o.theirs));
                ++bad;
            }
            bad += o.bad;
        };
        for (int it = 0; it < 12; ++it) {
            const bool shortT = it % 4 == 3;  // every fourth table is shorter than the minimum
            d.Write("sstraits.txt", Join(gen.Table(shortT ? 29 : 30 + gen.U(3), "TTTT")));
            run("sstraits", CheckSecondarySkills, !shortT);
            d.Write("hotraits.txt", Join(gen.Table(shortT ? 157 : 158, "TNNTNNTNNT", 2)));
            run("hotraits", CheckHeroes, !shortT);
            d.Write("hctraits.txt", Join(gen.Table(shortT ? 19 : 20, "TF" + std::string(49, 'N'), 2)));
            run("hctraits", CheckHeroClasses, !shortT);
            {
                Rows t = gen.Table(shortT ? 91 : 92, "TTNXXXX" + std::string(22, 'N') + "TTTT");
                for (int r : {0, 1, 2, 3, 4, 15, 16, 17, 78, 79, 80})
                    if (r < int(t.size())) t[r] = gen.Row("T");
                d.Write("sptraits.txt", Join(t));
                run("sptraits", CheckSpells, !shortT);
            }
            d.Write("HeroSpec.txt", Join(gen.Table(shortT ? 157 : 158, "TTT", 2)));
            run("HeroSpec", CheckHeroSpecialties, !shortT);
            d.Write("walls.txt", Join(gen.Table(shortT ? 178 : 181, "TN", 3)));
            run("walls", CheckWalls, !shortT);
            {
                const bool shortBall = shortT && it % 8 == 3, shortMove = shortT && !shortBall;
                d.Write("ballist.txt", Join(gen.Table(shortBall ? 5 : 6, "TT" + std::string(8, 'N') + "T", 2)));
                Rows m = gen.Table(shortMove ? 22 : 23, "TN", 2);
                for (int r = 2; r < 8 && r < int(m.size()); ++r) m[r] = gen.Row("TNTNTN");
                d.Write("movement.txt", Join(m));
                run("ballist/movement", CheckBallisticsMovement, !shortT);
            }
            d.Write("building.txt", Join(gen.Table(267 + gen.U(2), "NNNNNNNT")));
            run("building", CheckBuildingCosts, true);
            {
                Rows t = gen.Table(shortT ? 178 : 184 + gen.U(2), "FFFF" + std::string(6, 'N') + std::string(12, 'F') + "NN", 2);
                d.Write("cranim.txt", Join(t));
                run("cranim", CheckCreatureAnimations, !shortT);
            }
            d.Write("crbanks.txt", Join(gen.Table(shortT ? 12 : 46, "T" + std::string(25, 'N'), 2)));
            run("crbanks", CheckCreatureBanks, !shortT);
            {
                std::string names;
                for (int i = 0; i < 232 + int(gen.U(3)); ++i) names += gen.Text() + "\r\n";
                d.Write("objnames.txt", names);
                run("objnames", CheckObjectTypes, true);
            }
            {
                // Artifacts: slot flags follow one of the 15 masks (otherwise the original's mask search runs
                // past the array).
                Rows t = gen.Table(shortT ? 145 : 146, "T", 2);
                for (size_t r = 2; r < t.size(); ++r) {
                    const uint32_t mask = h3::game::kArtifactSlotMasks[gen.U(h3::game::kArtifactPositionCount)];
                    std::vector<std::string> row = {gen.Text(8), gen.Num()};
                    for (int k = 0; k < 19; ++k) {
                        static const char* kOn[] = {"x", "X", "-", "1", "\xa0"};
                        static const char* kOff[] = {"", " ", "  "};
                        row.push_back((mask >> slotBit[k]) & 1 ? kOn[gen.U(5)] : kOff[gen.U(3)]);
                    }
                    static const char* kClass[] = {"R", "J", "N", "T", "S", "r", "j", "", "Relic", "x"};
                    row.push_back(kClass[gen.U(10)]);
                    row.push_back(gen.Text(8));
                    t[r] = row;
                }
                d.Write("artraits.txt", Join(t));
                Rows s;
                for (int i = 0; i < 19; ++i) s.push_back({gen.Text(3)});  // the slot pool is sized by the real file too
                d.Write("artslots.txt", Join(s));
                run("artraits", CheckArtifacts, !shortT);
            }
        }
        for (const char* k : kKeys) RefPurge(k);
    }
    // Restore the image's real tables (the tests that follow take them from LOD).
    for (const char* k : kKeys) RefPurge(k);
    std::printf("  synthetic runs %d (of them with a short table %d)\n", runs, shortRuns);
    CHECK_EQ(bad, 0);
}

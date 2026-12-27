// Diff tests of the small hero queries homm3-decomp's hero.cpp has as their own functions (h3/game/hero_state,
// victory, h3/combat/battle_stack, cast_spell, h3/ui/advmap/adv_cells) and of the morale and luck descriptions
// (h3/ui/screens/morale_texts): the image's function runs on our records written into image buffers, ours on the same
// records; results (and for the queries the whole hero record) are compared. The inputs reach every branch: the
// artifacts each bonus counts (alone and together), the specialties, skill levels from -128 to 127 (Eagle Eye's
// factor table is read on both sides of its four entries), owners from -128 to 127 and every facing byte.
#include <windows.h>

#include "difftest/combat_stand.h"
#include "h3/combat/cast_spell.h"
#include "h3/game/victory.h"
#include "h3/ui/advmap/adv_cells.h"
#include "h3/ui/screens/morale_texts.h"
#include "h3/ui/screens/screen.h"

using namespace combat_stand;

namespace {
namespace hq {
// ENG addresses (GOG translated by the map; no RUS).
constexpr ref::Addr kTypeCount = {0x4e25b0, 0};     // thiscall hero::creatureTypeCount(type) -> int
constexpr ref::Addr kUpgrade = {0x4e25e0, 0};       // thiscall hero::upgradeCreatures(from, to)
constexpr ref::Addr kBelongs = {0x4d92c0, 0};       // thiscall hero::belongsToHuman() -> u8
constexpr ref::Addr kSpeedBonus = {0x4e5d10, 0};    // thiscall hero::getCombatSpeedBonus() -> long
constexpr ref::Addr kHitPoints = {0x4e5df0, 0};     // thiscall hero::getHitPointBonus(type) -> long
constexpr ref::Addr kEagleEye = {0x4e4690, 0};      // thiscall hero::getEagleEyeChance() -> float
constexpr ref::Addr kDuration = {0x4e5020, 0};      // thiscall hero::getSpellDurationBonus() -> int
constexpr ref::Addr kHeroStand = {0x4d9380, 0};     // thiscall hero::getStandSequence() -> hero_seqid
constexpr ref::Addr kBoatStand = {0x4d93d0, 0};     // thiscall boat::getStandSequence() -> hero_seqid
constexpr uint32_t kFacing = 0x47;                         // hero +0x47; boat +0x1b
}  // namespace hq

// The artifacts the bonuses count, drawn often.
constexpr int32_t kCounted[] = {97, 69, 99, 94, 95, 96, 131, 63, 64, 65, 76, 77, 78, 139};
}  // namespace

TEST(Diff_HeroQueries) {
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    if (!Eng()) SKIP("ENG addresses only");
    std::mt19937 r(41);
    BattleField f;
    const CombatContext c = s.Context(f, 2);
    uint8_t* g = s.Game();
    const std::vector<uint8_t> savedPlayers(g + ca::kPlayers, g + ca::kPlayers + 8 * ca::kPlayerSize);
    static h3::map::NewMapGame game;  // the players' human flags (game::isHuman)
    Counter results, records;
    int refused = 0, runs[9] = {};
    std::vector<uint8_t> boat(0x28, 0);
    for (int it = 0; it < test::Cases(20000); ++it) {
        HeroState h = RandomHero(r);
        for (int k = 0; k < h3::game::kArtifactSlotCount; ++k)
            if (r() % 4 == 0) h.bodyArtifacts[k].id = kCounted[r() % std::size(kCounted)];
        for (int k = 0; k < 7; ++k) {
            static const int32_t kTypes[] = {-1, 0, 10, 11, 143, 144, 145, -2, 1000};
            h.armyTypes[k] = r() % 3 ? int32_t(r() % 3 ? 10 + r() % 2 : r() % 150) : kTypes[r() % std::size(kTypes)];
            static const int32_t kCounts[] = {0, 1, -1, 2, INT32_MAX, INT32_MIN};
            h.armyCounts[k] = r() % 2 ? int32_t(r() % 50) : kCounts[r() % std::size(kCounts)];
        }
        h.secSkill[11] = int8_t(r() % 3 ? int(r() % 4) : int(int8_t(r())));  // Eagle Eye
        static const int8_t kOwners[] = {-128, -2, -1, 0, 1, 7, 8, 9, 100, 127};
        h.owner = r() % 2 ? kOwners[r() % std::size(kOwners)] : int8_t(r() % 8);
        h.unk47 = uint8_t(r() % 2 ? r() % 8 : r());
        uint8_t* e = s.heroes[0];
        PutHero(e, h);
        const int op = it % 9;
        ++runs[op];
        const std::string where = "it " + Str(it) + " op " + Str(op);
        switch (op) {
        case 0: {
            static const int32_t kAsk[] = {-1, 10, 11, 0, 144, 145};
            const int32_t type = r() % 2 ? kAsk[r() % std::size(kAsk)] : h.armyTypes[r() % 7];
            results.Check(ref::CallThis<int>(hq::kTypeCount, Vp(e), type) == h3::game::CreatureTypeCount(h, type),
                          where + " creatureTypeCount " + Str(type));
            break;
        }
        case 1: {
            const int32_t from = r() % 2 ? 10 : h.armyTypes[r() % 7], to = r() % 2 ? 11 : int32_t(r() % 150) - 1;
            ref::CallThis<void>(hq::kUpgrade, Vp(e), from, to);
            h3::game::UpgradeCreatures(h, from, to);
            break;
        }
        case 2: {
            for (int p = 0; p < 8; ++p) {
                const uint8_t human = uint8_t(r() % 2 ? 0 : 1 + r() % 3);
                g[ca::kPlayers + size_t(p) * ca::kPlayerSize + 0xe2] = human;
                game.players[size_t(p)].human = human;
            }
            const bool theirs = ref::CallThis<uint8_t>(hq::kBelongs, Vp(e)) != 0;
            results.Check(theirs == h3::game::BelongsToHuman(game, h), where + " belongsToHuman owner " + Str(h.owner));
            break;
        }
        case 3: {
            const std::optional<int32_t> ours = CombatSpeedBonus(h, c);
            if (!ours) {
                ++refused;
                continue;
            }
            results.Check(ref::CallThis<int32_t>(hq::kSpeedBonus, Vp(e)) == *ours, where + " getCombatSpeedBonus");
            break;
        }
        case 4: {
            const int32_t type = int32_t(r() % h3::game::kCreatureCount);
            const std::optional<int32_t> ours = HitPointBonus(h, type, c);
            if (!ours) {
                ++refused;
                continue;
            }
            results.Check(ref::CallThis<int32_t>(hq::kHitPoints, Vp(e), type) == *ours,
                          where + " getHitPointBonus " + Str(type));
            break;
        }
        case 5: {
            const std::optional<float> ours = EagleEyeChance(h, c);
            if (!ours) {
                ++refused;
                continue;
            }
            const float theirs = ref::CallThis<float>(hq::kEagleEye, Vp(e));
            results.Check(std::memcmp(&theirs, &*ours, 4) == 0,
                          where + " getEagleEyeChance level " + Str(h.secSkill[11]) + ": " + std::to_string(theirs) +
                              "/" + std::to_string(*ours));
            break;
        }
        case 6:
            results.Check(ref::CallThis<int>(hq::kDuration, Vp(e)) == SpellDurationBonus(h, c),
                          where + " getSpellDurationBonus");
            break;
        case 7:
            results.Check(ref::CallThis<int>(hq::kHeroStand, Vp(e)) == h3::ui::advmap::StandSequence(int8_t(h.unk47)),
                          where + " hero::getStandSequence " + Str(h.unk47));
            break;
        case 8: {
            boat[hq::kFacing - 0x47 + 0x1b] = h.unk47;
            results.Check(ref::CallThis<int>(hq::kBoatStand, Vp(boat.data())) == h3::ui::advmap::StandSequence(int8_t(h.unk47)),
                          where + " boat::getStandSequence " + Str(h.unk47));
            break;
        }
        }
        std::vector<uint8_t> mine(h3::game::kHeroStateSize, 0);
        h3::game::HeroToBytes(h, mine.data());
        std::memset(mine.data() + h3::game::kHeroBiographyOffset, 0, 16);  // as PutHero
        records.Check(std::memcmp(e, mine.data(), h3::game::kHeroStateSize) == 0, where + " the hero record");
    }
    std::memcpy(g + ca::kPlayers, savedPlayers.data(), savedPlayers.size());
    std::printf("  runs %d %d %d %d %d %d %d %d %d, refused %d (a hero id past the specialty table)\n", runs[0], runs[1],
                runs[2], runs[3], runs[4], runs[5], runs[6], runs[7], runs[8], refused);
    CHECK_EQ(results.bad, 0);
    CHECK_EQ(records.bad, 0);
}

namespace {
namespace mt {
constexpr ref::Addr kHeroMorale = {0x4dc590, 0};   // thiscall hero::getMoraleDescription(std::string* out)
constexpr ref::Addr kHeroLuck = {0x4dcd30, 0};     // thiscall hero::getLuckDescription(std::string* out)
constexpr ref::Addr kGroupMorale = {0x44b630, 0};  // thiscall armyGroup::(out, creature, morale, hero*, town*, hero*,
                                                   //   group*, magicTerrain, groupAlignments)
constexpr ref::Addr kGroupLuck = {0x44be90, 0};    // thiscall armyGroup::(out, creature, luck, hero*, town*, hero*,
                                                   //   group*, magicTerrain)
constexpr ref::Addr kBuildingName = {0x460cc0, 0};  // fastcall getBuildingName(town, building) -> const char*
constexpr ref::Addr kMoraleInfo = {0x6a5824, 0};   // const char*[42]
constexpr ref::Addr kLuckInfo = {0x6a5394, 0};     // const char*[25]
constexpr ref::Addr kGeneralText = {0x6a5dc4, 0};  // genrltxt.txt resource: line pointers at +0x20
}  // namespace mt

// A jump to a thunk over the entry of an image function, undone on destruction.
class Detour {
public:
    Detour(ref::Addr func, const void* thunk) : at_(At<uint8_t>(func)) {
        std::memcpy(saved_, at_, 5);
        const int32_t rel = int32_t(reinterpret_cast<uintptr_t>(thunk) - (uintptr_t(at_) + 5));
        at_[0] = 0xE9;
        std::memcpy(at_ + 1, &rel, 4);
        FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
    }
    ~Detour() {
        std::memcpy(at_, saved_, 5);
        FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
    }
    Detour(const Detour&) = delete;
    Detour& operator=(const Detour&) = delete;

private:
    uint8_t* at_;
    uint8_t saved_[5] = {};
};

// Building names for both sides: "<b town.building>".
std::string g_buildingNames[10][44];
const char* __fastcall FakeBuildingName(int town, int building) {
    if (town < 0 || town >= 10 || building < 0 || building >= 44) return "<b?>";
    return g_buildingNames[town][building].c_str();
}

// The image's text arrays pointed at test lines (each names its index; the formatted ones carry the original's
// conversions), restored on destruction.
struct FakeMoraleTexts {
    std::vector<std::string> morale, luck, general;
    std::vector<const char*> moralePtr, luckPtr, generalPtr;
    uint32_t savedMorale[42], savedLuck[25], savedGeneral;
    uint8_t res[0x40] = {};
    FakeMoraleTexts() {
        for (int i = 0; i < 42; ++i) {
            std::string s = "<m" + std::to_string(i);
            if (i == 24 || i == 25 || i == 36) s += " %d";
            if (i == 29) s += " %d %d";
            if (i >= 32 && i <= 35) s += " %s";
            // Lines of different lengths (up to ~60 characters, as the game's): the descriptions' appends then take
            // both arms of the string's growth (a buffer large enough, a reallocation) at different points.
            morale.push_back(s + ">" + std::string(size_t(i * 13 % 61), '.'));
        }
        for (int i = 0; i < 25; ++i) {
            std::string s = "<l" + std::to_string(i);
            if (i == 19 || i == 20) s += " %d";
            if (i == 10 || i == 23) s += " %s";
            luck.push_back(s + ">" + std::string(size_t(i * 17 % 53), '.'));
        }
        for (int i = 0; i < 1000; ++i) general.push_back("<g" + std::to_string(i) + ">");
        for (const auto& s : morale) moralePtr.push_back(s.c_str());
        for (const auto& s : luck) luckPtr.push_back(s.c_str());
        for (const auto& s : general) generalPtr.push_back(s.c_str());
        std::memcpy(savedMorale, At<uint8_t>(mt::kMoraleInfo), sizeof savedMorale);
        std::memcpy(savedLuck, At<uint8_t>(mt::kLuckInfo), sizeof savedLuck);
        std::memcpy(At<uint8_t>(mt::kMoraleInfo), moralePtr.data(), sizeof savedMorale);
        std::memcpy(At<uint8_t>(mt::kLuckInfo), luckPtr.data(), sizeof savedLuck);
        savedGeneral = *At<uint32_t>(mt::kGeneralText);
        Put32(res + 0x20, uint32_t(uintptr_t(generalPtr.data())));
        *At<uint32_t>(mt::kGeneralText) = uint32_t(uintptr_t(res));
        for (int t = 0; t < 10; ++t)
            for (int b = 0; b < 44; ++b) g_buildingNames[t][b] = "<b" + std::to_string(t) + "." + std::to_string(b) + ">";
    }
    // oor-recheck hero-ui: an edited text in a LOD may hold empty lines (ARRAYTXT / GENRLTXT). With `on`, about a
    // third of the lines (the same on both sides) are empty for this case, else all are back.
    std::vector<std::string> fullMorale, fullLuck, fullGeneral;
    void Blank(bool on, uint32_t seed) {
        if (fullMorale.empty()) {
            fullMorale = morale;
            fullLuck = luck;
            fullGeneral = general;
        }
        std::mt19937 rb(seed);
        auto apply = [&](std::vector<std::string>& lines, const std::vector<std::string>& full,
                         std::vector<const char*>& ptrs) {
            for (size_t i = 0; i < lines.size(); ++i) {
                lines[i] = on && rb() % 3 == 0 ? std::string() : full[i];
                ptrs[i] = lines[i].c_str();
            }
        };
        apply(morale, fullMorale, moralePtr);
        apply(luck, fullLuck, luckPtr);
        apply(general, fullGeneral, generalPtr);
        std::memcpy(At<uint8_t>(mt::kMoraleInfo), moralePtr.data(), sizeof savedMorale);
        std::memcpy(At<uint8_t>(mt::kLuckInfo), luckPtr.data(), sizeof savedLuck);
        Put32(res + 0x20, uint32_t(uintptr_t(generalPtr.data())));
    }
    ~FakeMoraleTexts() {
        std::memcpy(At<uint8_t>(mt::kMoraleInfo), savedMorale, sizeof savedMorale);
        std::memcpy(At<uint8_t>(mt::kLuckInfo), savedLuck, sizeof savedLuck);
        *At<uint32_t>(mt::kGeneralText) = savedGeneral;
    }
    h3::ui::screens::MoraleTexts Ours(const AttackStand& s) const {
        h3::ui::screens::MoraleTexts t;
        t.moraleInfo = [this](int i) { return i >= 0 && i < 42 ? morale[size_t(i)].c_str() : ""; };
        t.luckInfo = [this](int i) { return i >= 0 && i < 25 ? luck[size_t(i)].c_str() : ""; };
        t.general = [this](int i) { return i >= 0 && i < 1000 ? general[size_t(i)].c_str() : ""; };
        t.buildingName = [](int town, int building) { return FakeBuildingName(town, building); };
        t.armyName = [&s](int type, int count) {
            const auto& c = s.db.creatures;
            if (type < 0 || size_t(type) >= c.size()) return "";
            return count == 1 ? c[size_t(type)].nameSingular.c_str() : c[size_t(type)].namePlural.c_str();
        };
        t.artifactName = [&s](int a) {
            return a >= 0 && size_t(a) < s.db.artifacts.size() ? s.db.artifacts[size_t(a)].name.c_str() : "";
        };
        return t;
    }
};

// The image's std::string result of a member with a hidden return slot.
template <class... A>
std::string ImageString(ref::Addr f, void* self, A... args) {
    uint8_t out[16] = {};
    ref::CallThis<void*>(f, self, Vp(out), args...);
    return TakeImageString(out);
}
}  // namespace

// The morale and luck descriptions (h3/ui/screens/morale_texts) against the image's on random heroes, groups and
// towns: every flag bit, the morale and luck artifacts, the skills at -1..4 and odd levels, the Grail towns, holy
// ground, evil fog, the clover field and cursed ground, the creatures with their own lines (angels, dragons, devils,
// minotaurs, halflings, undead, creatures without morale), alignments mixed and grouped.
TEST(Diff_MoraleTexts) {
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    if (!Eng()) SKIP("ENG addresses only");
    FakeMoraleTexts fake;
    Detour building(mt::kBuildingName, reinterpret_cast<const void*>(&FakeBuildingName));
    const h3::ui::screens::MoraleTexts texts = fake.Ours(s);
    std::mt19937 r(97);
    Counter heroMorale, heroLuck, groupMorale, groupLuck;
    int refused = 0, empty = 0;
    // Branch coverage: every line the descriptions can add must appear in some case.
    static const char* const kLines[] = {"<m27>", "<m28>", "<m29", "<m30>", "<m31>", "<m32", "<m33", "<m34", "<m35",
                                         "<m36", "<m38>", "<m39>", "<m40>", "<m41>", "<m24", "<m25", "<m26>", "<m19>",
                                         "<m20>", "<m21>", "<m22>", "<g438>", "<l22>", "<l23", "<l24>", "<l10 -1>",
                                         "<l10 +3>", "<l14>", "<l17>", "<l19", "<l20", "<b0.26>", "<b1.26>", "<b0.22>",
                                         "<b1.21>", "+1", "always lucky"};
    int seen[std::size(kLines)] = {};
    std::vector<uint8_t> townRecords(16 * 0x168);
    uint8_t* g = s.Game();
    const std::vector<uint8_t> savedPlayers(g + ca::kPlayers, g + ca::kPlayers + 8 * ca::kPlayerSize);
    static const int32_t kArtifacts[] = {108, 45, 0x31, 50, 51, 46, 47, 48, 0x54, 0x55};
    static const int32_t kTypes[] = {0x0c, 0x0d, 0x36, 0x37, 0x44, 0x45, 0x4e, 0x4f, 0x8a, 0x70, 0x71, 0x72, 0x73,
                                     0x92, 0x38, 0x40, 0x3a, 0x3c, 0x91, 0x95};
    for (int it = 0; it < test::Cases(16000); ++it) {
        fake.Blank(it % 8 == 7, uint32_t(it));  // empty lines of an edited LOD text (oor-recheck hero-ui)
        LuckMoraleWorld lw;
        lw.masks = &s.masks;
        lw.mapKind = int32_t(r() % 3);
        Put32(g + ca::kMapKind, uint32_t(lw.mapKind));
        lw.towns.resize(16);
        std::fill(townRecords.begin(), townRecords.end(), uint8_t(0));
        for (size_t t = 0; t < lw.towns.size(); ++t) {
            TownBuildings& tb = lw.towns[t];
            tb.type = uint8_t(r() % 9);
            for (int k = 0; k < 2; ++k) {
                tb.built[k] = r() % 2 ? uint32_t(r()) : 0;
                tb.built2[k] = r() % 2 ? uint32_t(r()) : 0;
            }
            uint8_t* rec = townRecords.data() + t * 0x168;
            rec[4] = tb.type;
            std::memcpy(rec + 0x150, tb.built, 8);
            std::memcpy(rec + 0x158, tb.built2, 8);
        }
        Put32(g + ca::kTowns, uint32_t(uintptr_t(townRecords.data())));
        for (int p = 0; p < 8; ++p) {
            LuckMoraleWorld::Player& pl = lw.players[size_t(p)];
            pl.townsCount = int8_t(r() % 5);
            for (int8_t& t : pl.towns) t = int8_t(r() % 16);
            uint8_t* rec = g + ca::kPlayers + size_t(p) * ca::kPlayerSize;
            rec[0x3e] = uint8_t(pl.townsCount);
            std::memcpy(rec + 0x40, pl.towns, sizeof pl.towns);
        }
        HeroState h[2] = {RandomHero(r), RandomHero(r)};
        for (HeroState& x : h) {
            x.owner = int8_t(r() % 3 ? int(r() % 8) : -1);
            if (r() % 2) x.flags = uint32_t(r()) & (r() % 8 ? ~0xc00000u : ~0u);  // the cheats sometimes
            for (int k : {6, 9}) x.secSkill[k] = int8_t(r() % 6 == 0 ? int(int8_t(r())) : int(r() % 6) - 1);
            for (int k = 0; k < h3::game::kArtifactSlotCount; ++k)
                if (r() % 3 == 0) x.bodyArtifacts[k].id = kArtifacts[r() % std::size(kArtifacts)];
        }
        PutHero(s.heroes[0], h[0]);
        PutHero(s.heroes[1], h[1]);
        BattleField f;
        const CombatContext c = s.Context(f, lw.mapKind);
        const int op = it % 4;
        std::optional<std::string> ours;
        std::string theirs;
        if (op == 0) {
            ours = h3::ui::screens::HeroMoraleDescription(h[0], texts, c, lw);
            if (ours) theirs = ImageString(mt::kHeroMorale, Vp(s.heroes[0]));
        } else if (op == 1) {
            ours = h3::ui::screens::HeroLuckDescription(h[0], texts, c, lw);
            if (ours) theirs = ImageString(mt::kHeroLuck, Vp(s.heroes[0]));
        } else {
            int32_t group[14], enemy[14];
            auto pick = [&]() {
                return r() % 4 == 0 ? -1
                       : r() % 2    ? kTypes[r() % std::size(kTypes)]
                                    : int32_t(r() % h3::game::kCreatureCount);
            };
            for (int k = 0; k < 7; ++k) {
                group[k] = pick();
                enemy[k] = pick();
                group[7 + k] = enemy[7 + k] = 1;
            }
            int32_t creature = r() % 3 == 0 ? kTypes[r() % std::size(kTypes)] : group[r() % 7];
            if (creature == -1) creature = int32_t(r() % h3::game::kCreatureCount);
            static const int32_t kValues[] = {-3, -2, -1, 0, 1, 2, 3, 4, -4, 500, -128, 127};
            const int32_t value = kValues[r() % std::size(kValues)];
            static const int32_t kTerrains[] = {-1, 0, 1, 2, 3, 3, 3, 4, 4, 4, 5, 5, 6, 9};
            const int32_t terrain = kTerrains[r() % std::size(kTerrains)];
            const bool withHero = r() % 4 != 0, withTown = r() % 2, withOther = r() % 2, withEnemy = r() % 2;
            const size_t townIndex = r() % 16;
            const TownBuildings* town = withTown ? &lw.towns[townIndex] : nullptr;
            void* townRec = withTown ? townRecords.data() + townIndex * 0x168 : nullptr;
            const HeroState* oh = withHero ? &h[0] : nullptr;
            const HeroState* eh = withOther ? &h[1] : nullptr;
            void* ohp = withHero ? s.heroes[0] : nullptr;
            void* ehp = withOther ? s.heroes[1] : nullptr;
            if (op == 2) {
                const bool grouped = r() % 2;
                ours = h3::ui::screens::GroupMoraleDescription(group, creature, value, oh, town, eh,
                                                                withEnemy ? enemy : nullptr, terrain, grouped, texts,
                                                                c, lw);
                if (ours)
                    theirs = ImageString(mt::kGroupMorale, Vp(group), creature, value, ohp, townRec, ehp,
                                         Vp(withEnemy ? enemy : nullptr), terrain, uint32_t(grouped));
            } else {
                ours = h3::ui::screens::GroupLuckDescription(creature, value, oh, town, eh, withEnemy ? enemy : nullptr,
                                                              terrain, texts, c, lw);
                if (ours)
                    theirs = ImageString(mt::kGroupLuck, Vp(group), creature, value, ohp, townRec, ehp,
                                         Vp(withEnemy ? enemy : nullptr), terrain);
            }
        }
        if (!ours) {
            ++refused;
            continue;
        }
        if (ours->empty()) ++empty;
        for (size_t i = 0; i < std::size(kLines); ++i)
            if (ours->find(kLines[i]) != std::string::npos) ++seen[i];
        Counter* k = op == 0 ? &heroMorale : op == 1 ? &heroLuck : op == 2 ? &groupMorale : &groupLuck;
        k->Check(*ours == theirs, "it " + Str(it) + " op " + Str(op) + ":\n    image \"" + theirs + "\"\n    ours  \"" +
                                      *ours + "\"");
    }
    Put32(g + ca::kTowns, 0);
    std::memcpy(g + ca::kPlayers, savedPlayers.data(), savedPlayers.size());
    std::printf("  hero morale %d, hero luck %d, group morale %d, group luck %d (empty %d), refused %d\n",
                heroMorale.runs, heroLuck.runs, groupMorale.runs, groupLuck.runs, empty, refused);
    for (const Counter* k : {&heroMorale, &heroLuck, &groupMorale, &groupLuck}) CHECK_EQ(k->bad, 0);
    for (size_t i = 0; i < std::size(kLines); ++i)
        if (!seen[i]) test::Fail(__FILE__, __LINE__, std::string("no case reached the line ") + kLines[i]);
}

namespace {
namespace ib {
constexpr ref::Addr kShowMorale = {0x4f3930, 0};   // thiscall game::showMoraleInfo(hero*, mbType)
constexpr ref::Addr kShowLuck = {0x4f3bd0, 0};     // thiscall game::showLuckInfo(hero*, mbType)
constexpr ref::Addr kNormalDialog = {0x4f6c00, 0};  // fastcall normalDialog(text, mbType, x, y, 8 more)
}  // namespace ib

// The image's normalDialog call: its text and arguments.
struct DialogCall {
    std::string text;
    int args[11] = {};
    int calls = 0;
};
DialogCall g_dialog;
void __fastcall CaptureNormalDialog(const char* text, int type, int x, int y, int r1, int e1, int r2, int e2,
                                    int special, int timeout, int r3, int e3) {
    g_dialog.text = text ? text : "";
    const int a[11] = {type, x, y, r1, e1, r2, e2, special, timeout, r3, e3};
    std::memcpy(g_dialog.args, a, sizeof a);
    ++g_dialog.calls;
}
}  // namespace

// game::showMoraleInfo and showLuckInfo (h3/ui/screens/morale_texts MoraleInfoBox, LuckInfoBox) against the image's:
// the image's normalDialog is caught and its text and arguments compared with ours (normalDialog(text, mbType, -1,
// 28, icon, 0, -1, 0, -1, 0, -1, 0)). The heroes are random as in Diff_MoraleTexts (flags with the cheats, the
// morale and luck artifacts, Leadership and Luck from -128 to 127, the Grail towns), so every sign of the value (the
// three icons) and the empty description's line are reached.
TEST(Diff_MoraleInfoBoxes) {
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    if (!Eng()) SKIP("ENG addresses only");
    FakeMoraleTexts fake;
    Detour building(mt::kBuildingName, reinterpret_cast<const void*>(&FakeBuildingName));
    Detour dialog(ib::kNormalDialog, reinterpret_cast<const void*>(&CaptureNormalDialog));
    const h3::ui::screens::MoraleTexts texts = fake.Ours(s);
    std::mt19937 r(131);
    Counter morale, luck;
    int refused = 0;
    std::array<int, 6> icons{};  // 11..16
    int emptyMorale = 0, emptyLuck = 0;
    std::vector<uint8_t> townRecords(16 * 0x168);
    uint8_t* g = s.Game();
    const std::vector<uint8_t> savedPlayers(g + ca::kPlayers, g + ca::kPlayers + 8 * ca::kPlayerSize);
    static const int32_t kArtifacts[] = {108, 45, 0x31, 50, 51, 46, 47, 48, 0x54, 0x55};
    int blanked = 0;
    for (int it = 0; it < test::Cases(6000); ++it) {
        // OORU3-T2: empty lines of an edited LOD text (the description strings' c_str NULL arms in the image).
        fake.Blank(it % 8 == 7, uint32_t(it));
        blanked += it % 8 == 7;
        LuckMoraleWorld lw;
        lw.masks = &s.masks;
        lw.mapKind = int32_t(r() % 3);
        Put32(g + ca::kMapKind, uint32_t(lw.mapKind));
        lw.towns.resize(16);
        std::fill(townRecords.begin(), townRecords.end(), uint8_t(0));
        for (size_t t = 0; t < lw.towns.size(); ++t) {
            TownBuildings& tb = lw.towns[t];
            tb.type = uint8_t(r() % 9);
            for (int k = 0; k < 2; ++k) {
                tb.built[k] = r() % 2 ? uint32_t(r()) : 0;
                tb.built2[k] = r() % 2 ? uint32_t(r()) : 0;
            }
            uint8_t* rec = townRecords.data() + t * 0x168;
            rec[4] = tb.type;
            std::memcpy(rec + 0x150, tb.built, 8);
            std::memcpy(rec + 0x158, tb.built2, 8);
        }
        Put32(g + ca::kTowns, uint32_t(uintptr_t(townRecords.data())));
        for (int p = 0; p < 8; ++p) {
            LuckMoraleWorld::Player& pl = lw.players[size_t(p)];
            pl.townsCount = int8_t(r() % 5);
            for (int8_t& t : pl.towns) t = int8_t(r() % 16);
            uint8_t* rec = g + ca::kPlayers + size_t(p) * ca::kPlayerSize;
            rec[0x3e] = uint8_t(pl.townsCount);
            std::memcpy(rec + 0x40, pl.towns, sizeof pl.towns);
        }
        HeroState h = RandomHero(r);
        h.owner = int8_t(r() % 3 ? int(r() % 8) : -1);
        // Half the heroes plain (no flags, no bonuses): the zero value and the empty description.
        if (r() % 2) {
            h.flags = uint32_t(r()) & (r() % 8 ? ~0xc00000u : ~0u);
            for (int k : {6, 9}) h.secSkill[k] = int8_t(r() % 6 == 0 ? int(int8_t(r())) : int(r() % 6) - 1);
            for (int k = 0; k < h3::game::kArtifactSlotCount; ++k)
                if (r() % 3 == 0) h.bodyArtifacts[k].id = kArtifacts[r() % std::size(kArtifacts)];
        } else {
            h.flags = 0;
            h.moraleBonus = int8_t(int(r() % 7) - 3);
            h.luckBonus = int8_t(int(r() % 7) - 3);
            for (int k : {6, 9}) h.secSkill[k] = 0;
            for (int k = 0; k < h3::game::kArtifactSlotCount; ++k) h.bodyArtifacts[k].id = -1;
        }
        PutHero(s.heroes[0], h);
        BattleField f;
        const CombatContext c = s.Context(f, lw.mapKind);
        const bool isLuck = it % 2;
        const int mbType = int(r() % 4) + 1;
        const std::optional<h3::ui::screens::InfoBox> ours =
            isLuck ? h3::ui::screens::LuckInfoBox(h, texts, c, lw) : h3::ui::screens::MoraleInfoBox(h, texts, c, lw);
        if (!ours) {
            ++refused;
            continue;
        }
        g_dialog = DialogCall{};
        ref::CallThis<void>(isLuck ? ib::kShowLuck : ib::kShowMorale, Vp(g), Vp(s.heroes[0]), mbType);
        const int expected[11] = {mbType, -1, 28, ours->icon, 0, -1, 0, -1, 0, -1, 0};
        const bool same = g_dialog.calls == 1 && g_dialog.text == ours->text &&
                          std::memcmp(g_dialog.args, expected, sizeof expected) == 0;
        if (ours->icon >= 11 && ours->icon <= 16) ++icons[size_t(ours->icon - 11)];
        if (!isLuck && ours->text.find("<m23>") != std::string::npos) ++emptyMorale;
        if (isLuck && ours->text.find("<l18>") != std::string::npos) ++emptyLuck;
        (isLuck ? luck : morale)
            .Check(same, "it " + Str(it) + ": image (" + Str(g_dialog.calls) + " calls, icon " +
                             Str(g_dialog.args[3]) + ") \"" + g_dialog.text + "\"\n    ours (icon " + Str(ours->icon) +
                             ") \"" + ours->text + "\"");
    }
    Put32(g + ca::kTowns, 0);
    std::memcpy(g + ca::kPlayers, savedPlayers.data(), savedPlayers.size());
    fake.Blank(false, 0);
    std::printf("  morale boxes %d, luck boxes %d, refused %d; icons 11..16: %d %d %d %d %d %d; empty descriptions: "
                "morale %d, luck %d; %d cases with empty text lines\n",
                morale.runs, luck.runs, refused, icons[0], icons[1], icons[2], icons[3], icons[4], icons[5],
                emptyMorale, emptyLuck, blanked);
    CHECK_EQ(morale.bad, 0);
    CHECK_EQ(luck.bad, 0);
    for (int k = 0; k < 6; ++k)
        if (!icons[size_t(k)]) test::Fail(__FILE__, __LINE__, "no box with icon " + Str(11 + k));
    CHECK(emptyMorale > 0);
    CHECK(emptyLuck > 0);
}

namespace {
namespace ew {
constexpr ref::Addr kTimeOut = {0x4f6bc0, 0};    // fastcall normalDialogTimeOut(text, mbType, timeOut, x, y, 7 more)
constexpr ref::Addr kFileError = {0x4f40f0, 0};  // fastcall fileError(name)
constexpr ref::Addr kMemError = {0x4f4950, 0};   // memError()
constexpr ref::Addr kShutDown = {0x4f3d20, 0};   // fastcall shutDown(message)
}  // namespace ew
std::string g_shutDownText;
int g_shutDowns = 0;
void __fastcall CaptureShutDown(const char* text) {
    g_shutDownText = text ? text : "(null)";
    ++g_shutDowns;
}
}  // namespace

// normalDialogTimeOut, fileError and memError (h3/ui/screens/screen NormalDialogTimeOut, FileErrorDialog,
// MemErrorMessage) against the image's: normalDialog and shutDown are caught. The arguments take odd values; the file
// names run up to the 500-byte buffer's limit (one past it is refused: the original writes over its stack).
TEST(Diff_ErrorDialogs) {
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    if (!Eng()) SKIP("ENG addresses only");
    FakeMoraleTexts fake;
    fake.general[11] = "Cannot open the file %s.";
    fake.generalPtr[11] = fake.general[11].c_str();
    fake.general[223] = "Out of memory!";
    fake.generalPtr[223] = fake.general[223].c_str();
    Detour dialog(ib::kNormalDialog, reinterpret_cast<const void*>(&CaptureNormalDialog));
    Detour shutDown(ew::kShutDown, reinterpret_cast<const void*>(&CaptureShutDown));
    std::mt19937 r(5150);
    int timeOuts = 0, files = 0, refused = 0, bad = 0;
    auto same = [](const h3::ui::screens::NormalDialogArgs& a) {
        const int expected[11] = {a.type, a.x, a.y, a.res1, a.extra1, a.res2, a.extra2, a.special, a.timeout, a.res3,
                                  a.extra3};
        return g_dialog.calls == 1 && g_dialog.text == a.text && std::memcmp(g_dialog.args, expected, sizeof expected) == 0;
    };
    for (int it = 0; it < test::Cases(2000) && bad < 5; ++it) {
        // normalDialogTimeOut.
        int v[11];
        for (int& x : v) x = r() % 3 ? int(r() % 40) - 2 : int(r());
        const std::string text = "box " + Str(it);
        g_dialog = DialogCall{};
        ref::CallFast<void>(ew::kTimeOut, text.c_str(), v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7], v[8], v[9], v[10]);
        const h3::ui::screens::NormalDialogArgs o =
            h3::ui::screens::NormalDialogTimeOut(text, v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7], v[8], v[9], v[10]);
        ++timeOuts;
        if (!same(o)) {
            ++bad;
            test::Fail(__FILE__, __LINE__, "normalDialogTimeOut it " + Str(it));
        }
        // fileError.
        static const size_t kLengths[] = {0, 1, 12, 300, 476, 477, 478, 600};
        const std::string name(r() % 2 ? kLengths[r() % std::size(kLengths)] : size_t(r() % 60), char('a' + it % 26));
        const std::optional<h3::ui::screens::NormalDialogArgs> f =
            h3::ui::screens::FileErrorDialog(fake.general[11].c_str(), name.c_str());
        if (!f) {
            ++refused;
            continue;
        }
        g_dialog = DialogCall{};
        ref::CallFast<void>(ew::kFileError, name.c_str());
        ++files;
        if (!same(*f)) {
            ++bad;
            test::Fail(__FILE__, __LINE__, "fileError it " + Str(it) + ": \"" + g_dialog.text + "\" / \"" + f->text + "\"");
        }
    }
    // memError: shutDown's message.
    g_shutDowns = 0;
    ref::CallFast<void>(ew::kMemError);
    const std::string mem = h3::ui::screens::MemErrorMessage(fake.general[223].c_str());
    if (g_shutDowns != 1 || g_shutDownText != mem)
        test::Fail(__FILE__, __LINE__, "memError: \"" + g_shutDownText + "\" / \"" + mem + "\"");
    std::printf("  normalDialogTimeOut %d, fileError %d (refused %d: past the buffer), memError 1\n", timeOuts, files,
                refused);
    CHECK_EQ(bad, 0);
    CHECK(refused > 0);
}

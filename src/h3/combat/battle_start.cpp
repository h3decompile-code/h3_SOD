#include "h3/combat/battle_start.h"
#include "h3/core/refusal.h"
#include "h3/game/town_state.h"

#include <algorithm>
#include <cstring>

#include "h3/adv/hero_magic.h"
#include "h3/adv/terrain_cost.h"
#include "h3/combat/cast_spell.h"
#include "h3/combat/damage.h"
#include "h3/combat/human.h"
#include "h3/combat/next_army.h"
#include "h3/map/h3m_random.h"
#include "h3/mod/hdplus.h"
#include "h3/mod/options.h"

namespace h3::combat {

namespace {

constexpr int32_t kCatapult = Raw(CreatureId::Catapult), kBallista = Raw(CreatureId::Ballista),
                  kFirstAidTent = Raw(CreatureId::FirstAidTent), kAmmoCart = Raw(CreatureId::AmmoCart);
constexpr uint32_t kInBoat = 0x40000;    // hero +0x105 bit 18
constexpr int kTownTower = Raw(TownType::Tower), kTownStronghold = Raw(TownType::Stronghold),
              kTownFortress = Raw(TownType::Fortress);
constexpr int32_t kPrimarySkillCap = 99;  // hero::getPrimarySkill caps a primary skill at 99
// CombatContext::mapKind: 0 RoE, 1 AB, 2 SoD.
constexpr int32_t kMapAB = 1, kMapSoD = 2;
// The cell's flags (BattleSite::flags, the map cell's +0x0c).
constexpr uint32_t kSiteBeach = 0x200, kSiteEntrance = 0x1000;
// type_point: x in bits 0..9, y in bits 16..25, z in bits 26..29 (a signed 4-bit field).
constexpr int kPointYShift = 16, kPointZShift = 26;
// advManager::moreTreesNear: the kind of scenery around the battle site (BattleSite::trees).
constexpr int32_t kTreesDeadVegetation = 0, kTreesMountains = 1, kTreesForest = 2;
// The war machines' and towers' deployment hexes (left / right side); the towers stand off the field.
constexpr int32_t kCatapultHex = 0x77;
constexpr int32_t kBallistaHexLeft = 0x33, kBallistaHexRight = 0x43;
constexpr int32_t kFirstAidTentHexLeft = 0x99, kFirstAidTentHexRight = 0xa9;
constexpr int32_t kAmmoCartHexLeft = 0x12, kAmmoCartHexRight = 0x20;
constexpr int32_t kKeepHex = 0xfe, kUpperTowerHex = 0xff, kLowerTowerHex = 0xfb;
// generateMap: the hexes' screen geometry (pixels; an odd row is shifted half a hex left).
constexpr int32_t kHexWidthPx = 44, kHexHalfWidthPx = 22, kRowHeightPx = 42;
constexpr int32_t kHexLeftPx = 36, kHexCenterXPx = 58;  // column 0 of an even row
constexpr int32_t kHexTopPx = 86, kHexBottomPx = 128, kHexFootBottomPx = 138;  // row 0
// obstacleBits: bit 2 a wall or obstacle; the low 6 bits any obstacle.
constexpr uint8_t kObstacleBlocked = 2;
constexpr int32_t kObstacleBitsMask = 0x3f;
constexpr int32_t kObstacleShapes = 91;      // s_obstacleInfo rows (TPickANumber(0, 90))
constexpr int32_t kElevationOverlays = 34;   // s_elevationOverlay rows (TPickANumber(0, 33))
constexpr int32_t kWallSections = 18;        // s_wallTraits[town][18], the battle's wall levels
constexpr int32_t kBattleSounds = 8;         // battle01..08.wav
constexpr int32_t kCombatMusic = 4;          // combat01..04 music
constexpr int32_t kGateRow = 5;              // the row of the gate hexes (kGateHex / 17)
constexpr int32_t kLargeObstacleChance = 40;  // percent: a large obstacle (elevation overlay) is placed
// placeObstacle: the anchors TPickANumber draws (row 1 column 1 .. row 9 column 15), the last column a shape may
// reach, and the columns its cells must stay inside.
constexpr int32_t kObstacleFirstHex = 0x12, kObstacleLastHex = 0xa8;
constexpr int32_t kObstacleLastColumn = 15, kObstacleMinColumn = 3, kObstacleMaxColumn = 13;
// The wall sections (s_wallTraits columns): the walls a castle strengthens and the towers' covers.
constexpr int32_t kSectionUpperWall = 6, kSectionMidUpperWall = 8, kSectionMidLowerWall = 10, kSectionLowerWall = 12;
constexpr int32_t kSectionKeepCover = 15, kSectionLowerTowerCover = 16, kSectionUpperTowerCover = 17;
constexpr int32_t kTownTypes = content::IdTraits<TownType>::kOriginalCount;      // 9: the siege tables' rows
constexpr int32_t kHeroClasses = content::IdTraits<HeroClass>::kOriginalCount;   // 18
constexpr int32_t kCreatureTypes = content::IdTraits<CreatureId>::kOriginalCount;  // 150

// TPickANumber(low, high): pick() takes Range(0, left - 1) as the rank among the numbers not taken yet; low - 1 when
// none is left.
struct Picker {
    int32_t low, left;
    std::vector<uint8_t> available;
    Picker(int32_t lo, int32_t hi) : low(lo), left(hi - lo + 1), available(size_t(hi - lo + 1), 1) {}
    int32_t Pick(Random& rng) {
        if (left <= 0) return low - 1;
        // rng: GOG 0x50c761 (TPickANumber::pick)
        int32_t skip = rng.Range(0, left - 1);
        size_t idx = 0;
        for (;; ++idx) {
            if (available[idx]) {
                if (skip == 0) break;
                --skip;
            }
        }
        --left;
        available[idx] = 0;
        return low + int32_t(idx);
    }
};

bool InBoat(const game::HeroState* h) { return h && (h->flags & kInBoat); }

// hero::getPrimarySkill(2): the spell power, 1..99.
int32_t HeroPower(const game::HeroState& h) {
    const int8_t v = h.primarySkill[Raw(PrimarySkill::SpellPower)];
    return v > kPrimarySkillCap ? kPrimarySkillCap : v < 1 ? 1 : v;
}
// hero::getPrimarySkill(0 / 1): attack and defense, 0..99.
int32_t HeroSkill(const game::HeroState& h, int k) {
    const int8_t v = h.primarySkill[k];
    return v > kPrimarySkillCap ? kPrimarySkillCap : v < 1 ? 0 : v;
}

bool Built(uint64_t mask, int building) { return (mask >> building) & 1; }

// army::init(type, count, hero, side, index, hex, slot): army::initialize with the grid cells, the unicorn aura and
// the retaliations; army::loadResources returns at once in a quick combat.
std::optional<bool> Deploy(Battle& b, int32_t side, int32_t index, int32_t type, int32_t count,
                           const game::HeroState* hero, int32_t hex, int32_t slot, const CombatContext& c) {
    // A type outside the table (a hacked army's int16 slot) reads the exe's row (UI round 22, CreatureStatsAt);
    // unknown memory there is refused by InitStack.
    if (index < 0 || index >= kStacksPerSide) return H3_REFUSED;
    const StackRef r{int8_t(side), int8_t(index)};
    b.Links(r).auraTargets.clear();  // army::initClean
    b.Links(r).auraSources.clear();
    const uint32_t now = Shown(b) ? b.view->Time() : c.now;  // army::initClean reads the clock
    if (!InitStack(b.At(r), type, count, hero, side, index, hex, slot, now, b.field, c)) return H3_REFUSED;
    if (hex >= 0 && hex < kHexCount && !AddAura(b, r)) return H3_REFUSED;
    return true;
}

}  // namespace

StartExeData StartExeData::Rus() {
    StartExeData d;
    d.deployHexes = 0x63c088;
    d.deploySurrounded = 0x63c0c0;
    d.deploySpread = 0x63c0f8;
    d.deployGrouped = 0x63c1bc;
    d.obstacles = 0x63b7a8;
    d.overlays = 0x63aea0;
    d.landMine = 0x63bee0;
    d.boatHexes = 0x63c348;
    d.archers = 0x63bf68;
    d.moatDamage = 0x63acf8;
    return d;
}

bool LoadStartConstants(const res::ExeImage& exe, const StartExeData& d, StartConstants& out) {
    auto read = [&](uint32_t va, void* dst, size_t size) {
        const uint8_t* p = exe.At(va, size);
        if (!p) return false;
        std::memcpy(dst, p, size);
        return true;
    };
    auto shape = [&](uint32_t va, ObstacleShape& s) {
        const uint8_t* p = exe.At(va, 0x14);
        if (!p) return false;
        std::memcpy(&s.terrainMask, p, 2);
        std::memcpy(&s.specialMask, p + 2, 2);
        s.minRow = p[4];
        s.width = p[5];
        if (p[6] > 8) return false;  // the offsets end at +0x10
        s.cells.assign(reinterpret_cast<const int8_t*>(p + 8), reinterpret_cast<const int8_t*>(p + 8) + p[6]);
        return true;
    };
    if (!read(d.deployHexes, out.deployHexes, sizeof out.deployHexes) ||
        !read(d.deploySurrounded, out.deploySurrounded, sizeof out.deploySurrounded) ||
        !read(d.deploySpread, out.deploySpread, sizeof out.deploySpread) ||
        !read(d.deployGrouped, out.deployGrouped, sizeof out.deployGrouped) ||
        !read(d.boatHexes, out.boatHexes, sizeof out.boatHexes) || !read(d.archers, out.archers, sizeof out.archers) ||
        !read(d.moatDamage, out.moatDamage, sizeof out.moatDamage) || !shape(d.landMine, out.landMine))
        return false;
    out.obstacles.assign(kObstacleShapes, {});
    for (size_t i = 0; i < out.obstacles.size(); ++i)
        if (!shape(d.obstacles + uint32_t(i) * 0x14, out.obstacles[i])) return false;
    out.overlays.assign(kElevationOverlays, {});
    for (size_t i = 0; i < out.overlays.size(); ++i) {
        const uint8_t* p = exe.At(d.overlays + uint32_t(i) * 0x44, 0x44);
        if (!p) return false;
        std::memcpy(&out.overlays[i].terrainMask, p, 2);
        std::memcpy(&out.overlays[i].specialMask, p + 2, 2);
        std::memcpy(out.overlays[i].blocked.data(), p + 0xc, 50);
    }
    return true;
}

// advManager::moreTreesNear 0x41adb0.
std::optional<int32_t> MoreTreesNear(const map::MapBody& m, int32_t width, int32_t height, int32_t x, int32_t y,
                                     int32_t z) {
    int32_t trees = 0, dead = 0, mountains = 0;
    const int32_t top = std::max(y - 3, 0), bottom = std::min(y + 4, height);
    const int32_t left = std::max(x - 3, 0), right = std::min(x + 4, width);
    for (int32_t py = top; py < bottom; ++py)
        for (int32_t px = left; px < right; ++px) {
            // Inlined here: type_point::isValid GOG 0x4b1330 (getCell's test: x and y only; the loop stays on the map)
            const int64_t i = (int64_t(z) * m.size + py) * m.size + px;
            if (i < 0 || uint64_t(i) >= m.cells.size()) return H3_REFUSED;
            switch (m.cells[size_t(i)].objectType) {
            case Raw(ObjectType::Brush):
            case Raw(ObjectType::Bush):
            case Raw(ObjectType::OakTrees):
            case Raw(ObjectType::PineTrees):
            case Raw(ObjectType::Trees):
            case Raw(ObjectType::WillowTrees):
            case Raw(ObjectType::YuccaTrees): ++trees; break;
            case Raw(ObjectType::DeadVegetation): ++dead; break;
            case Raw(ObjectType::Hill):
            case Raw(ObjectType::Mound):
            case Raw(ObjectType::Mountain):
            case Raw(ObjectType::Outcropping):
            case Raw(ObjectType::VolcanicTent):
            case Raw(ObjectType::Volcano): ++mountains; break;
            default: break;
            }
        }
    if (trees < dead && mountains < dead) return int32_t(kTreesDeadVegetation);
    if (trees < mountains && dead < mountains) return int32_t(kTreesMountains);
    return int32_t(kTreesForest);
}

std::optional<BattleSite> SiteAt(const map::MapBody& m, const map::MapObjects& s,
                                 const std::vector<game::HeroState>& heroes, const std::vector<MineInfo>* mines,
                                 int32_t width, int32_t height, int32_t x, int32_t y, int32_t z) {
    // advManager::getCell: a point outside the map (x, y) reads cell 0.
    const bool valid = x >= 0 && y >= 0 && x < width && y < height;
    const int64_t i = valid ? (int64_t(z) * m.size + y) * m.size + x : 0;
    if (i < 0 || uint64_t(i) >= m.cells.size()) return H3_REFUSED;
    const map::MapCell& cell = m.cells[size_t(i)];
    BattleSite site;
    site.x = int16_t(x);
    site.y = int16_t(y);
    site.z = int16_t(z);
    // getMapObject / getMapExtraInfo: a hero's cell reads what is under a visible hero, a boat's what it obscures.
    if (cell.objectType == Raw(ObjectType::Hero)) {
        if (cell.setup >= heroes.size()) return H3_REFUSED;
        const game::HeroState& h = heroes[cell.setup];
        site.objectType = h.isVisible ? h.objectTypeUnder : 0;
        site.extraInfo = h.objectBelowSetup;
    } else {
        const std::optional<int32_t> type = map::CellObjectType(cell, s);
        const std::optional<uint32_t> data = map::CellObjectData(cell, s);
        if (!type || !data) return H3_REFUSED;
        site.objectType = *type;
        site.extraInfo = *data;
    }
    site.flags = cell.flags;
    site.terrain = cell.terrain;
    site.objectIndex = cell.objectSubtype;
    std::vector<adv::HeroUnder> under(heroes.size());
    for (size_t k = 0; k < heroes.size(); ++k)
        under[k] = {heroes[k].isVisible, heroes[k].objectTypeUnder, heroes[k].objectBelowFlag};
    const std::optional<int32_t> special = adv::SpecialTerrain(cell, s, under);
    if (!special) return H3_REFUSED;
    site.specialTerrain = *special;
    const std::optional<int32_t> trees = MoreTreesNear(m, width, height, x, y, z);
    if (!trees) return H3_REFUSED;
    site.trees = *trees;
    site.mines = mines;
    return site;
}

namespace {

// LoadOorSiegeRows' GOG addresses (homm3-decomp DATA()).
constexpr uint32_t kGogWallTraits = 0x66d848;      // combatManager::s_wallTraits[9][18], 0x24 each
constexpr uint32_t kGogArcherTraits = 0x63cf88;    // combatManager::s_archerTraits[9], 0x20 each
constexpr uint32_t kGogCreatureTraits = 0x6703b8;  // akCreatureTypeTraits[150], 0x74 each (+0x0c m_sprite_name)
constexpr uint32_t kGogImageBase = 0x400000, kGogImageEnd = 0x6b6000;  // SizeOfImage: every page inside is mapped
constexpr uint32_t kFirstMappedAddress = 0x10000, kKernelHalf = 0x80000000u;  // the null page's end; the kernel's half
constexpr uint32_t kGogClassTraits = 0x67d868;     // akHeroClassTraits[18], 0x40 each (+0 m_townType)
constexpr uint32_t kGogTerrainBackgrounds = 0x63d2f0;  // g_terrainCombatBackgrounds[10][3]
constexpr uint32_t kGogHeroSprites = 0x63bd40;     // g_combatHeroSprites[9][2], 0x10 each (+0 m_defName)
// .data ranges the running GOG exe never writes, [first, end):
struct StaticRange {
    uint32_t first, end;
};
constexpr StaticRange kGogStaticData[] = {
    {0x65e000, 0x65f21c},  // the CRT initializer tables __xc_a..__xt_z (LIBCMT crt0init: _initterm only reads them)
    {0x6755b8, 0x675be8},  // g_campaignBuildingIconNames[9][...] (customcampaign.cpp: read by getIconName only)
    {0x67ff50, 0x67ff50 + 5 * 144 * 8},  // g_mouseHotSpots[5][144] (mousemgr.cpp: read by the pointer code only)
};
// The campaign map region traits (campaignmap.cpp, TRegionTraits of 0x6c): text loading sets each record's first dword
// (m_name) at run time (campaignmap.cpp:681); the offsets and image names after it stay as the file has them.
constexpr StaticRange kGogRegionTraits[] = {
    {0x661000, 0x661000 + 0x6c * 4},  // g_good2RegionTraits[4]
    {0x6611b0, 0x6611b0 + 0x6c * 3},  // g_good3RegionTraits[3]
    {0x6612f8, 0x6612f8 + 0x6c * 7},  // g_evil1RegionTraits[7] (4 bytes after good 3's end)
};


// n bytes at va that the running GOG exe holds as the file has them (nullptr: run-time memory or outside the image).
const uint8_t* GogFixed(const res::ExeImage& exe, uint32_t va, size_t n) {
    if (const uint8_t* p = exe.AtReadOnly(va, n)) return p;
    for (const StaticRange& r : kGogStaticData)
        if (va >= r.first && va + n <= r.end) return exe.At(va, n);
    for (const StaticRange& r : kGogRegionTraits)
        if (va >= r.first && va + n <= r.end) {
            const uint32_t off = (va - r.first) % 0x6c;
            if (off >= 4 && off + n <= 0x6c) return exe.At(va, n);
        }
    // akCreatureTypeTraits[0..149].m_sprite_name: the crtraits.txt parser rewrites the names and numbers, not it.
    if (n == 4 && va >= kGogCreatureTraits && va < kGogCreatureTraits + kCreatureTypes * 0x74 &&
        (va - kGogCreatureTraits) % 0x74 == 0x0c)
        return exe.At(va, n);
    // akHeroClassTraits[0..17].m_townType: the hctraits.txt parser sets the name, aggression and chances, not it
    // (herodefs.cpp:355).
    if (n == 4 && va >= kGogClassTraits && va < kGogClassTraits + kHeroClasses * 0x40 &&
        (va - kGogClassTraits) % 0x40 == 0)
        return exe.At(va, n);
    return nullptr;
}

uint32_t GogU32(const uint8_t* p) {
    uint32_t v;
    std::memcpy(&v, p, 4);
    return v;
}

// A pointer the original reads through: below 0x10000 or from 0x80000000 it faults (the null page, the kernel's
// half: the exe is not large address aware), inside the image it is mapped, elsewhere the process's layout decides.
OorRead GogAddress(uint32_t p) {
    if (p < kFirstMappedAddress || p >= kKernelHalf) return OorRead::Faults;
    return p >= kGogImageBase && p < kGogImageEnd ? OorRead::Runs : OorRead::Unknown;
}

}  // namespace

HeroSpriteName HeroSpriteRead(const StartConstants& k, int32_t heroClass, int32_t sex) {
    HeroSpriteName out;
    if (!k.oorExe) return out;
    const res::ExeImage& exe = *k.oorExe;
    const uint32_t row = kGogClassTraits + uint32_t(heroClass) * 0x40;
    if (GogAddress(row) == OorRead::Faults) {
        out.read = OorRead::Faults;
        return out;
    }
    const uint8_t* t = GogFixed(exe, row, 4);
    if (!t) return out;
    out.town = int32_t(GogU32(t));
    auto entry = [&](int32_t sx, uint32_t& name) {
        const uint32_t e = kGogHeroSprites + uint32_t(out.town) * 0x20 + uint32_t(sx) * 0x10;
        if (GogAddress(e) == OorRead::Faults) return OorRead::Faults;
        const uint8_t* p = GogFixed(exe, e, 4);
        if (!p) return OorRead::Unknown;
        name = GogU32(p);
        return GogAddress(name);
    };
    if (sex != -1) {
        out.read = entry(sex, out.name);
        return out;
    }
    uint32_t n0 = 0, n1 = 0;
    const OorRead r0 = entry(0, n0), r1 = entry(1, n1);
    out.read = r0 == r1 ? r0 : OorRead::Unknown;
    out.name = n0 == n1 ? n0 : 0;
    return out;
}

HeroSpriteRecord HeroSpriteRecordRead(const StartConstants& k, int32_t heroClass, int32_t sex) {
    HeroSpriteRecord out;
    if (!k.oorExe || sex < 0 || sex > 1) return out;
    const HeroSpriteName r = HeroSpriteRead(k, heroClass, sex);
    if (r.read != OorRead::Runs) return out;
    const res::ExeImage& exe = *k.oorExe;
    // The name: fixed bytes, or a string of the initialized .data that names a DEF (the exe's literals live there:
    // "CH00.DEF" at GOG 0x66feb4, "ObLPs03.def" 0x66d2e8 - nothing writes them). A .data run that is no printable DEF
    // name may be a buffer the game rewrites: not known.
    constexpr size_t kLongestName = 64;  // a DEF name; a longer run of bytes is not one
    std::string name;
    bool fromData = false;
    for (uint32_t at = r.name;; ++at) {
        const uint8_t* c = GogFixed(exe, at, 1);
        if (!c) {
            c = exe.At(at, 1);
            fromData = true;
        }
        if (!c || name.size() > kLongestName) return out;
        if (*c == 0) break;
        name += char(*c);
    }
    if (fromData) {
        const bool printable = std::all_of(name.begin(), name.end(), [](char ch) { return ch >= 0x20 && ch < 0x7f; });
        const bool def = name.size() > 4 && _stricmp(name.c_str() + name.size() - 4, ".def") == 0;
        if (!printable || !def) return out;
    }
    out.known = true;
    out.name = name;
    const uint32_t e = kGogHeroSprites + uint32_t(r.town) * 0x20 + uint32_t(sex) * 0x10;
    // The record's casting fields after the name pointer: x, y and the casting frame (one dword each).
    constexpr uint32_t kCastX = 0x4, kCastY = 0x8, kCastFrame = 0xc, kRecordEnd = 0x10;
    if (const uint8_t* p = GogFixed(exe, e + kCastX, kRecordEnd - kCastX)) {
        out.castKnown = true;
        out.castX = int32_t(GogU32(p));
        out.castY = int32_t(GogU32(p + (kCastY - kCastX)));
        out.castFrame = int32_t(GogU32(p + (kCastFrame - kCastX)));
    }
    return out;
}

bool LoadOorSiegeRows(const res::ExeImage& exe, StartConstants& out) {
    auto fixed = [&](uint32_t va, size_t n) { return GogFixed(exe, va, n); };
    auto u32 = GogU32;
    auto name = GogAddress;
    out.oorExe = &exe;
    if (!exe.AtReadOnly(kGogArcherTraits, kTownTypes * 0x20) ||
        !exe.At(kGogWallTraits, kTownTypes * kWallSections * 0x24))
        return false;
    for (int32_t type = -kSignedByteBias; type < kSignedByteBias; ++type) {
        if (type >= 0 && type <= Raw(TownType::Conflux)) continue;
        OorSiegeRow& row = out.oorSiege[size_t(type + kSignedByteBias)];
        const uint32_t walls = kGogWallTraits + uint32_t(type) * kWallSections * 0x24;
        // loadIcons: the sections in order, each section's five names in order (a type outside 0..8 is not the
        // Stronghold the RoE moat rule skips); the first fault or unknown read ends it.
        row.icons = OorRead::Runs;
        for (uint32_t w = 0; w < kWallSections && row.icons == OorRead::Runs; ++w)
            for (uint32_t i = 0; i < 5; ++i) {
                const uint8_t* p = fixed(walls + w * 0x24 + 8 + 4 * i, 4);
                if (!p) {  // run-time memory (all the rows lie inside the image)
                    row.icons = OorRead::Unknown;
                    break;
                }
                const uint32_t v = u32(p);
                if (v != 0 && name(v) != OorRead::Runs) {
                    row.icons = name(v);
                    break;
                }
            }
        row.hitPointsKnown = true;
        for (uint32_t w = 0; w < kWallSections; ++w) {
            const uint8_t* p = fixed(walls + w * 0x24 + 0x20, 2);
            if (!p) {
                row.hitPointsKnown = false;
                break;
            }
            std::memcpy(&row.hitPoints[w], p, 2);
        }
        // initializeArchers: the archer row (.rdata for every type), the creature's sprite name read and given to
        // GetSprite, then the missile name.
        const uint8_t* a = exe.AtReadOnly(kGogArcherTraits + uint32_t(type) * 0x20, 0x20);
        if (!a) return false;
        std::memcpy(row.archer, a, sizeof row.archer);
        const uint32_t spriteAt = kGogCreatureTraits + uint32_t(row.archer[0]) * 0x74 + 0x0c;
        if (spriteAt < kFirstMappedAddress || spriteAt >= kKernelHalf) {
            row.archers = OorRead::Faults;
        } else if (const uint8_t* sp = fixed(spriteAt, 4)) {
            row.archers = name(u32(sp));
            if (row.archers == OorRead::Runs) row.archers = name(uint32_t(row.archer[7]));
        } else {
            row.archers = OorRead::Unknown;
        }
    }
    return true;
}

// combatManager::determineCombatTerrain 0x4643b0.
std::optional<bool> DetermineCombatTerrain(Battle& b, const BattleSite& site, const CombatContext& c) {
    BattleField& f = b.field;
    // Inlined here: NewmapCell::getMapObject GOG 0x4fcbd0 (site.objectType: SiteAt reads what a hero or boat obscures)
    // Inlined here: NewmapCell::getMapExtraInfo GOG 0x4fcc30 (site.extraInfo, read the same way by SiteAt)
    // Inlined here: NewmapCell::getSpecialTerrain GOG 0x4fce20 (site.specialTerrain: SiteAt's adv::SpecialTerrain)
    f.specialTerrain = -1;
    b.onBoats = 0;
    b.antiMagicGarrison = 0;
    const bool entrance = (site.flags & kSiteEntrance) != 0;
    int32_t terrain;
    // The map point's z (a signed 4-bit field of type_point).
    int32_t z = int32_t((b.mapPoint >> kPointZShift) & 0xf);
    if (z & 8) z -= 16;
    if (f.hasTown) {
        // town::getNativeTerrain: the table by the signed char type, unchecked (a hacked type reads the words around).
        // Inlined here: town::getNativeTerrain GOG 0x5c1440
        terrain = c.constants->townNativeTerrain[int8_t(f.townType) + kSignedByteBias];
    } else if (InBoat(f.heroes[0]) || InBoat(f.heroes[1]) ||
               (site.objectType == Raw(ObjectType::Shipwreck) && entrance) ||
               (site.objectType == Raw(ObjectType::DerelictShip) && entrance)) {
        terrain = Raw(Terrain::Water);  // water: a battle on boats
        b.onBoats = 1;
    } else if (z > 0) {
        terrain = Raw(Terrain::Subterranean);  // subterranean
    } else if (site.objectType == Raw(ObjectType::Mine) && entrance) {
        if (!site.mines || site.extraInfo >= site.mines->size()) return H3_REFUSED;
        const MineInfo& mine = (*site.mines)[site.extraInfo];
        if (mine.type == Raw(content::Resource::Gold) || mine.type == Raw(content::Resource::Crystal) ||
            mine.abandoned) {
            terrain = Raw(Terrain::Subterranean);
        } else if (site.flags & kSiteBeach) {
            f.specialTerrain = kSpecialNone;
            terrain = Raw(Terrain::Sand);  // a beach: sand
        } else {
            terrain = int8_t(site.terrain);
        }
    } else if (site.flags & kSiteBeach) {
        f.specialTerrain = kSpecialNone;
        terrain = Raw(Terrain::Sand);
    } else {
        terrain = int8_t(site.terrain);
    }
    f.landType = terrain;
    switch (FromRaw<ObjectType>(site.specialTerrain)) {
    case ObjectType::CursedGround: f.specialTerrain = kSpecialCursedGround; break;
    case ObjectType::Garrison: b.antiMagicGarrison = site.objectIndex == 1; break;  // subtype 1: anti-magic
    case ObjectType::MagicPlains1: f.specialTerrain = kSpecialMagicPlains; break;
    case ObjectType::CloverField: f.specialTerrain = kSpecialCloverField; break;
    case ObjectType::EvilFog: f.specialTerrain = kSpecialEvilFog; break;
    case ObjectType::FieryFields: f.specialTerrain = kSpecialFieryFields; break;
    case ObjectType::HolyGrounds: f.specialTerrain = kSpecialHolyGround; break;
    case ObjectType::LucidPools: f.specialTerrain = kSpecialLucidPools; break;
    case ObjectType::MagicClouds: f.specialTerrain = kSpecialMagicClouds; break;
    case ObjectType::Rocklands: f.specialTerrain = kSpecialRocklands; break;
    default: break;
    }
    return true;
}

// combatManager::getBackgroundName 0x4646d0.
int32_t BackgroundCode(Battle& b, const BattleSite& site) {
    const BattleField& f = b.field;
    int32_t code;
    if (f.siege > kSiegeNone) {
        code = kSiegeBackground + int8_t(f.townType);
    } else if (f.specialTerrain != -1 && f.specialTerrain != kSpecialNone) {
        code = kMagicBackground + f.specialTerrain;
    } else if (InBoat(f.heroes[0]) && InBoat(f.heroes[1])) {
        code = kBoatBackground;
    } else if (b.onBoats) {
        code = kDeckBackground;
    } else if (f.specialTerrain == kSpecialNone) {
        code = kBeachBackground;
    } else {
        // Inlined here: advManager::moreTreesNear GOG 0x41adb0 (site.trees: SiteAt's MoreTreesNear of the battle's cell)
        code = f.landType * 3 + site.trees;
    }
    b.combatCycleType = 1;
    b.combatFringe = -1;
    return code;
}

// combatManager::setupCombat 0x4639f0.
std::optional<bool> SetupCombat(Battle& b, const StartInputs& in, const CombatContext& c, Random& rng,
                                StartGlobals& g) {
    g.combatSeed = in.seed;
    // Inlined here: sRand GOG 0x50c5f0 (rng.Seed); advManager::getCell GOG 0x412bd0 (the caller's SiteAt: in.site)
    g.lastSeed = uint32_t(in.x) * 0x1aed3u + uint32_t(in.y) * 0x28f79u + 0x13ea1u;  // sRand keeps its seed
    rng.Seed(g.lastSeed);
    b.mapPoint = (uint32_t(uint16_t(in.site.x)) & 0x3ff) | ((uint32_t(uint16_t(in.site.y)) & 0x3ff) << kPointYShift) |
                 ((uint32_t(uint16_t(in.site.z)) & 0xf) << kPointZShift);
    b.autoRetreat = 1;
    BattleField& f = b.field;
    b.playerIds[0] = in.heroes[0] ? in.heroes[0]->owner : -1;
    f.heroes = {in.heroes[0], in.heroes[1]};
    b.playerIds[1] = in.rightPlayer;
    for (size_t side = 0; side < kSides; ++side) {
        b.hasArmyGroup[side] = true;
        b.armyGroupTypes[side] = in.groupTypes[side];
        b.armyGroupCounts[side] = in.groupCounts[side];
        const int32_t p = b.playerIds[side];
        if (p < 0) {
            b.notAi[side] = 0;
            b.localHuman[side] = 0;
            b.angelicAlliance[side] = 0;
        } else {
            if (p >= map::kPlayerCount) return H3_REFUSED;
            // Inlined here: game::isHuman GOG 0x4ce940 and game::isLocalHuman GOG 0x4ce970 (the player's flags)
            b.notAi[side] = in.players[size_t(p)].human;
            b.localHuman[side] = in.players[size_t(p)].localHuman;
            // not called here: playerData::hasGivenArtifact GOG 0x4bacb0 (the Angelic Alliance) - by design: the
            // caller evaluates it into players[] just before setupCombat (app/combat.cpp).
            b.angelicAlliance[side] = in.players[size_t(p)].angelicAlliance;
        }
        b.artifactCast[side] = 1;
        b.spellsCast[side] = 0;
        b.turnSinceLastEnchanter[side] = 30000;
    }
    if (!in.town) {
        f.siege = kSiegeNone;
        b.moatSecond = 0;
        f.hasMoat = 0;
        f.hasTown = false;
    } else {
        const StartTown& t = *in.town;
        f.hasTown = true;
        f.townType = uint8_t(t.type);
        f.townBuilt = t.built;
        f.townBuilt2 = t.built2;
        f.townLegal = t.legal;
        // The fort (7), citadel (8) and castle (9) in the built mask, tested in that order.
        const bool moat = !(t.type == kTownTower || (t.type == kTownStronghold && c.mapKind < kMapSoD));
        if (Built(t.built, Raw(BuildingId::Fort))) {
            f.siege = kSiegeFort;
            b.moatSecond = 0;
            f.hasMoat = 0;
        } else if (Built(t.built, Raw(BuildingId::Citadel)) || Built(t.built, Raw(BuildingId::Castle))) {
            f.siege = Built(t.built, Raw(BuildingId::Citadel)) ? kSiegeCitadel : kSiegeCastle;
            f.hasMoat = moat;
            b.moatSecond = t.type == kTownFortress;
        } else {
            f.siege = kSiegeNone;
            b.moatSecond = 0;
            f.hasMoat = 0;
        }
        f.siegeKind = kDrawbridgeUp;  // the drawbridge up
    }
    if (!DetermineCombatTerrain(b, in.site, c)) return H3_REFUSED;
    b.surrounded = in.surrounded;
    b.background = BackgroundCode(b, in.site);
    // getBackgroundName's terrain arm reads g_terrainCombatBackgrounds[terrain][trees] (GOG 0x63d2f0, 10 x 3 name
    // pointers). Only a town's native terrain can be outside 0..9: a town type outside 0..8 without a fort reads the
    // .rdata words around the native terrain table (oor-close-siege), 78 of the 247 values none of the ten. The entry
    // address faults (the null page, the kernel's half) or is somewhere ours does not model: refused.
    if (f.siege == kSiegeNone && f.specialTerrain == -1 && !(InBoat(f.heroes[0]) && InBoat(f.heroes[1])) &&
        !b.onBoats && (f.landType < Raw(Terrain::Dirt) || f.landType > Raw(Terrain::Rock))) {
        const uint32_t entry = kGogTerrainBackgrounds + uint32_t(f.landType) * 12 + uint32_t(in.site.trees) * 4;
        g.originalFaults = in.start && in.start->oorExe && GogAddress(entry) == OorRead::Faults;
        return H3_REFUSED;
    }
    return true;
}

// combatManager::initializeArchers 0x466c50.
// drawing only: ResourceManager::GetSprite GOG 0x55c7b0 - the towers' archer DEF (the combat screen loads it)
void InitializeArchers(Battle& b, const StartConstants& k) {
    for (TowerState& t : b.towers) t = TowerState{};
    if (b.field.siege < kSiegeCitadel) return;
    const int8_t type = int8_t(b.field.townType);
    const int32_t* traits = type >= 0 && type <= Raw(TownType::Conflux)
                                ? k.archers[type]
                                : k.oorSiege[size_t(type + kSignedByteBias)].archer;
    auto set = [&](TowerState& t, int32_t x, int32_t y) {
        t.kind = traits[0];
        t.sprites = true;
        t.x = x;
        t.y = y;
        t.orientation = 0;
        t.defGroup = 2;
        t.frame = 0;
    };
    set(b.towers[0], traits[1], traits[2]);
    if (b.field.siege == kSiegeCastle) {
        set(b.towers[1], traits[3], traits[4]);
        set(b.towers[2], traits[5], traits[6]);
    }
}

// combatManager::generateMap 0x4642d0.
void GenerateMap(Battle& b) {
    for (int32_t row = 0; row < kHexRows; ++row)
        for (int32_t col = 0; col < kHexColumns; ++col) {
            const size_t i = size_t(row * kHexColumns + col);
            const int16_t shift = (row & 1) ? -kHexHalfWidthPx : 0;
            b.squareX[i] = int16_t(col * kHexWidthPx + shift + kHexCenterXPx);
            b.squareY[i] = int16_t(row * kRowHeightPx + kHexBottomPx);
            const int16_t left = int16_t(col * kHexWidthPx + shift + kHexLeftPx);
            b.squareRect[i] = {left, int16_t(row * kRowHeightPx + kHexTopPx), int16_t(left + kHexWidthPx),
                               int16_t(row * kRowHeightPx + kHexBottomPx),
                               int16_t(row * kRowHeightPx + kHexFootBottomPx)};
            b.field.obstacleBits[i] = 0;
            b.obstacleIndex[i] = -1;
            b.field.cellSide[i] = -1;
            b.field.cellIndex[i] = -1;
            b.field.cellSecondHex[i] = -1;
            b.dead[i].count = 0;
            b.mouseShaded[i] = 0;
            b.backgroundOffset[i] = -1;
        }
}

// combatManager::loadArmies 0x463600.
std::optional<bool> LoadArmies(Battle& b, bool surrounded, const StartInputs& in, const CombatContext& c) {
    // not ported: army::loadResources GOG 0x43d9f0 — the stacks' sprites and sounds (the combat screen loads them).
    const StartConstants& k = *in.start;
    BattleField& f = b.field;
    // H3.CombatAnimation's LoHook 0x4631e6 (handler 0x10001190): the marks of the stacks, the heroes and the heroes'
    // flags of the battle before are cleared, the towers' are not.
    if (mod::SodSp(&mod::Options::SodSp::combatAnimation)) {
        constexpr size_t kClearedMarks = 0x2c;
        std::fill_n(b.redraw.begin(), kClearedMarks, uint8_t(0));
        mod::NoteChange("H3.CombatAnimation: a new battle's marks");
    }
    for (int32_t side = 0; side < kSides; ++side) {
        for (int32_t slot = 0; slot < kSideStacks; ++slot) {
            const StackRef r{int8_t(side), int8_t(slot)};
            BattleStack& s = b.At(r);
            s.count = 0;
            s.type = -1;
            InitCleanStack(s, Shown(b) ? b.view->Time() : c.now);  // timeGetTime: after the fade when shown
            b.Links(r).auraTargets.clear();
            b.Links(r).auraSources.clear();
        }
        b.stackCount[size_t(side)] = 0;
        const game::HeroState* hero = f.heroes[size_t(side)];
        if (!b.hasArmyGroup[size_t(side)]) return H3_REFUSED;  // getNumArmies on a null group
        const auto& types = b.armyGroupTypes[size_t(side)];
        const auto& counts = b.armyGroupCounts[size_t(side)];
        const bool grouped = hero && (hero->unk48 & 1) && b.notAi[size_t(side)];
        // Inlined here: armyGroup::getNumArmies GOG 0x44acc0 (minus 1: the deployment layout)
        int32_t layout = -1;
        for (int32_t t : types) layout += t != -1;
        int32_t placed = 0;
        for (int32_t i = 0; i < kHeroArmySlots; ++i) {
            if (types[size_t(i)] == -1) continue;
            int32_t hex;
            if (surrounded) {
                hex = k.deploySurrounded[side][placed];
            } else {
                const int32_t ordinal = grouped ? k.deployGrouped[layout][placed] : k.deploySpread[layout][placed];
                if (ordinal < 0 || ordinal > kHeroArmySlots - 1) return H3_REFUSED;
                hex = k.deployHexes[side][ordinal];
            }
            if (!Deploy(b, side, placed, types[size_t(i)], counts[size_t(i)], hero, hex, i, c)) return H3_REFUSED;
            ++placed;
        }
        if (hero && !surrounded) {
            const game::HeroTables& t = *c.tables;
            if (f.siege > kSiegeNone && side == 0) {
                if (!Deploy(b, 0, placed, kCatapult, 1, hero, kCatapultHex, -1, c)) return H3_REFUSED;
                ++placed;
            }
            if (game::WearsArtifact(*hero, Raw(ArtifactId::Ballista), t) && (f.siege == kSiegeNone || side != 1)) {
                if (!Deploy(b, side, placed, kBallista, 1, hero, side ? kBallistaHexRight : kBallistaHexLeft, -1, c))
                    return H3_REFUSED;
                ++placed;
            }
            if (game::WearsArtifact(*hero, Raw(ArtifactId::FirstAidTent), t)) {
                const int32_t tentHex = side ? kFirstAidTentHexRight : kFirstAidTentHexLeft;
                if (!Deploy(b, side, placed, kFirstAidTent, 1, hero, tentHex, -1, c))
                    return H3_REFUSED;
                ++placed;
            }
            if (game::WearsArtifact(*hero, Raw(ArtifactId::AmmoCart), t)) {
                if (!Deploy(b, side, placed, kAmmoCart, 1, hero, side ? kAmmoCartHexRight : kAmmoCartHexLeft, -1, c))
                    return H3_REFUSED;
                ++placed;
            }
        }
        if (side == 1 && f.siege > kSiegeFort) {
            // town::calcNumLevelArchers: 4 + the buildings both legal and built (the battle's town masks).
            game::TownState town;
            town.buildable = f.townLegal;
            town.built = f.townBuilt;
            int32_t archers = 0, archerLevel = 0;
            game::CalcNumLevelArchers(town, archers, archerLevel);
            if (!Deploy(b, 1, placed, kArrowTower, archers, hero, kKeepHex, -1, c)) return H3_REFUSED;
            b.towers[0].armySlot = placed;
            ++placed;
            if (f.siege == kSiegeCastle) {
                archers = (archers + 1) / 2;
                if (!Deploy(b, 1, placed, kArrowTower, archers, hero, kUpperTowerHex, -1, c)) return H3_REFUSED;
                b.towers[2].armySlot = placed;
                ++placed;
                if (!Deploy(b, 1, placed, kArrowTower, archers, hero, kLowerTowerHex, -1, c)) return H3_REFUSED;
                b.towers[1].armySlot = placed;
                ++placed;
            }
        }
        b.stackCount[size_t(side)] = placed;
    }
    return true;
}

// combatManager::initNonVisualVars 0x463c60.
std::optional<bool> InitNonVisualVars(Battle& b, const StartInputs& in, const CombatContext& c, StartGlobals& g) {
    BattleField& f = b.field;
    b.debugFlags = {};
    b.autoCombat = 0;
    b.battleOver = 0;
    b.anyActionTaken = 0;
    b.castleAttackDone = 0;
    game::HeroState* defender = in.heroes[1];
    if (defender) {
        b.originalAttack = HeroSkill(*defender, Raw(PrimarySkill::Attack));
        b.originalDefense = HeroSkill(*defender, Raw(PrimarySkill::Defense));
        b.originalPower = HeroPower(*defender);
        b.originalMana = defender->spellPoints;
        if (f.hasTown) {
            auto add = [&](int k, int v) { defender->primarySkill[k] = int8_t(defender->primarySkill[k] + v); };
            // SoD_SP's FixPrimaryOverflow skips a bonus by the skill each hook tests (mod::SkipTownCombatBonus).
            const auto skip = [&](int k, int8_t from) { return mod::SkipTownCombatBonus(defender->primarySkill[k], from); };
            constexpr int kAttack = Raw(PrimarySkill::Attack), kDefense = Raw(PrimarySkill::Defense),
                          kPower = Raw(PrimarySkill::SpellPower);
            switch (FromRaw<TownType>(int8_t(f.townType))) {
            case TownType::Tower:
                if (Built(f.townBuilt, Raw(BuildingId::Grail)))
                    defender->spellPoints = int16_t(defender->spellPoints + 150);
                break;
            case TownType::Inferno:
                if (Built(f.townBuilt2, Raw(BuildingId::Special21)) && !skip(kPower, 126))
                    add(kPower, 2);  // SoD_SP: 0x463976
                break;
            case TownType::Dungeon:
                if (Built(f.townBuilt, Raw(BuildingId::Grail)) && !skip(kPower, 116))
                    add(kPower, 12);  // SoD_SP: 0x4639a4
                break;
            case TownType::Stronghold:
                if (Built(f.townBuilt, Raw(BuildingId::Grail)) && !skip(kAttack, 108))
                    add(kAttack, 20);  // SoD_SP: 0x4639d2
                break;
            case TownType::Fortress:
                if (Built(f.townBuilt2, Raw(BuildingId::Special21)) && !skip(kDefense, 126))
                    add(kAttack, 2);  // SoD_SP: 0x4639fc
                if (Built(f.townBuilt2, Raw(BuildingId::Special22)) && !skip(kAttack, 126))
                    add(kDefense, 2);  // SoD_SP: 0x463a2f
                if (Built(f.townBuilt2, Raw(BuildingId::Grail))) {  // SoD_SP: 0x463a64
                    if (!skip(kAttack, 117)) add(kAttack, 10);
                    if (!skip(kDefense, 117)) add(kDefense, 10);
                }
                break;
            default: break;
            }
        }
    } else {
        b.originalAttack = 0;
        b.originalDefense = 0;
        b.originalPower = 0;
        b.originalMana = 0;
    }
    b.spellPower[0] = f.heroes[0] ? HeroPower(*f.heroes[0]) : 0;
    b.spellPower[1] = f.heroes[1] ? HeroPower(*f.heroes[1]) : 0;
    b.heroFlagFrame = {0, 3};
    b.reactionPlayed = {};
    b.heroReaction = {};
    b.eagleEye[0].clear();
    b.eagleEye[1].clear();
    b.nextAction = 0;
    b.summonedElemental = {-1, -1};
    b.lastCellIndex = -1;
    b.lastCommand = -99;
    b.currentActiveSide = 1;
    b.currentMonSide = 1;
    b.currentMonIndex = 0;
    g.retreated = 0;
    g.surrendered = 0;
    b.f132b2 = {};
    b.f132b0 = {};
    b.winner = 3;
    b.activeStack = StackRef{};
    // Inlined here: combatManager::turnOffHighlighter GOG 0x477e10 (false: no redraw marked)
    if (b.blueHighlight) {
        b.blueHighlight = 0;
        b.creatureAtMousePos = -1;
    }
    SetupAdjacency(b);
    GenerateMap(b);
    if (!LoadArmies(b, b.surrounded != 0, in, c)) return H3_REFUSED;
    // checkNativeTerrain (inlined).
    for (size_t side = 0; side < kSides; ++side) {
        b.onNativeTerrain[side] = 0;
        for (int32_t i = 0; i < b.stackCount[side]; ++i)
            if (b.stacks[side][size_t(i)].onNativeTerrain) {
                b.onNativeTerrain[side] = 1;
                break;
            }
    }
    return true;
}

namespace {

// combatManager::placeObstacle(id) 0x466010: TPickANumber(18, 168) draws anchors until the shape fits: a row at or
// below its first row, not the first column and not past column 15 with its width, no obstacle bits on the anchor
// or its cells (columns 3..13); on RoE/AB maps the shape keeps two hexes before a fortified Stronghold's wall. The
// obstacle (its DEF loaded, owner -1, visible, no damage or duration, no dispel effect) blocks its cells.
// drawing only: ResourceManager::GetSprite GOG 0x55c7b0 - the obstacle's DEF (the combat screen loads it)
std::optional<bool> PlaceRandomObstacle(Battle& b, const ObstacleShape& shape, int16_t id, const CombatContext& c,
                                        Random& rng) {
    const BattleField& f = b.field;
    // Inlined here: TPickANumber::TPickANumber GOG 0x50c6e0 and TPickANumber::pick GOG 0x50c740 (Picker, this file)
    Picker picker(kObstacleFirstHex, kObstacleLastHex);
    for (;;) {
        const int32_t hex = picker.Pick(rng);
        if (hex < kObstacleFirstHex) return false;
        const int32_t row = hex / kHexColumns, col = hex % kHexColumns;
        if (row < shape.minRow || col == 0 || shape.width + col > kObstacleLastColumn) continue;
        if (f.obstacleBits[size_t(hex)] & kObstacleBitsMask) continue;
        bool overlap = false;
        for (int8_t off : shape.cells) {
            int32_t cell = off + hex;
            if ((row & 1) && !((cell / kHexColumns) & 1)) --cell;
            const int32_t cc = cell % kHexColumns;
            if (cc < kObstacleMinColumn || cc > kObstacleMaxColumn) {
                overlap = true;
                break;
            }
            if (cell < 0 || cell >= kHexCount) return H3_REFUSED;
            if (f.obstacleBits[size_t(cell)] & kObstacleBitsMask) {
                overlap = true;
                break;
            }
        }
        if (overlap) continue;
        if (c.mapKind < kMapSoD && f.siege >= kSiegeCitadel && int8_t(f.townType) == kTownStronghold) {
            int32_t wall = c.constants->wallColumns[row];
            if (wall == kDrawbridgeHex) wall = 0x5d;
            if (wall - 2 <= shape.width + hex) continue;
        }
        if (!AddObstacle(b, shape.cells, uint8_t(hex), -1, 1, 0, 0, -1, hex, 2, id)) return H3_REFUSED;
        return true;
    }
}

// combatManager::placeLargeObstacle 0x4668a0: TPickANumber(0, 33) draws overlays until one fits the terrain; its
// hexes (up to 25, -1 ends) are blocked and counted, +0x53a0 keeps it.
int32_t PlaceLargeObstacle(Battle& b, uint32_t terrainMask, uint32_t specialMask, const StartConstants& k,
                           Random& rng) {
    // Inlined here: TPickANumber::TPickANumber GOG 0x50c6e0 and TPickANumber::pick GOG 0x50c740 (Picker, this file)
    Picker picker(0, kElevationOverlays - 1);
    int32_t id = picker.Pick(rng);
    for (;; id = picker.Pick(rng)) {
        if (id < 0) return 0;
        const ElevationOverlay& o = k.overlays[size_t(id)];
        if ((terrainMask & o.terrainMask) || (specialMask & o.specialMask)) break;
    }
    int32_t count = 0;
    for (int16_t hex : k.overlays[size_t(id)].blocked) {
        if (hex == -1) break;
        b.field.obstacleBits[size_t(hex)] |= kObstacleBlocked;
        ++count;
    }
    b.largeObstacle = id;
    return count;
}

// SoD_SP's AnchorBug after setupAndLoadObstacles (HiHook 0x465e70, handler 0x10002f20): in single player each obstacle
// of a listed shape loses the bit 0x01 on its anchor and puts it on one of its cells (mod::AnchorMoveOf). The handler
// writes the cell unchecked: the shapes' minimum rows and widths keep it on the field for every anchor placeObstacle
// draws (the Tower moat's land mines have no case).
// drawing only: ResourceManager::GetSprite GOG 0x55c7b0 - setupAndLoadObstacles' DEFs (the combat screen loads them)
void AnchorBugMove(Battle& b) {
    constexpr uint8_t kNotOrigin = 0xfe;  // all but obstacleBits 0x01
    if (!mod::AnchorBugOn()) return;
    for (const Battle::Obstacle& o : b.obstacles) {
        mod::AnchorMove m;
        if (!mod::AnchorMoveOf(o.shape, m)) continue;
        const int32_t cell = mod::AnchorCell(o.anchor, m);
        if (o.anchor >= kHexCount || cell < 0 || cell >= kHexCount) continue;  // not reached (see above)
        b.field.obstacleBits[o.anchor] &= kNotOrigin;
        b.field.obstacleBits[size_t(cell)] |= 1;
        mod::NoteChange("AnchorBug");
    }
}

}  // namespace

// combatManager::setupAndLoadObstacles 0x466290 (the original; SetupAndLoadObstacles adds SoD_SP's HiHook).
std::optional<bool> SetupAndLoadObstaclesOriginal(Battle& b, const StartInputs& in, const CombatContext& c,
                                                  Random& rng);

std::optional<bool> SetupAndLoadObstacles(Battle& b, const StartInputs& in, const CombatContext& c, Random& rng) {
    const std::optional<bool> r = SetupAndLoadObstaclesOriginal(b, in, c, rng);
    if (r) AnchorBugMove(b);
    return r;
}

// combatManager::setupAndLoadObstacles 0x466290.
std::optional<bool> SetupAndLoadObstaclesOriginal(Battle& b, const StartInputs& in, const CombatContext& c,
                                                  Random& rng) {
    const StartConstants& k = *in.start;
    BattleField& f = b.field;
    b.obstacleFrame = 0;
    b.largeObstacle = -1;
    if (b.surrounded) return true;
    const int8_t townType = int8_t(f.townType);
    if (f.siege > kSiegeNone) {
        if (townType < 0 || townType > Raw(TownType::Conflux)) {
            // s_wallTraits[type] past its 9 rows: the static words OpenBattle's loadIcons check let through, else
            // run-time memory (not reproduced).
            const OorSiegeRow& row = k.oorSiege[size_t(townType + kSignedByteBias)];
            if (!row.hitPointsKnown) return H3_REFUSED;
            for (size_t w = 0; w < kWallSections; ++w) b.wallLevel[w] = row.hitPoints[w];
        } else {
            if (!in.walls) return H3_REFUSED;
            for (size_t w = 0; w < kWallSections; ++w)
                b.wallLevel[w] = (*in.walls)[size_t(townType) * kWallSections + w].hitPoints;
        }
        b.wallLevel[kSectionUpperTowerCover] = 1;
        b.wallLevel[kSectionLowerTowerCover] = 1;
        b.wallLevel[kSectionKeepCover] = 1;
        b.wallFrame = b.wallLevel;
        if (f.siege == kSiegeCastle) {
            ++b.wallLevel[kSectionUpperWall];
            ++b.wallLevel[kSectionMidUpperWall];
            ++b.wallLevel[kSectionMidLowerWall];
            ++b.wallLevel[kSectionLowerWall];
        }
        for (int row = 0; row < kHexRows; ++row) f.obstacleBits[c.constants->wallColumns[row]] |= kObstacleBlocked;
        if (f.siege > kSiegeFort && townType == kTownTower) {
            // A Tower's moat is a minefield: one mine per row but the gate's.
            for (int row = 0; row < kHexRows; ++row) {
                if (row == kGateRow) continue;
                const int32_t hex = c.constants->moatA[row];
                const game::HeroState* hero = f.heroes[1];
                auto landMine = [&](int32_t power, int32_t level) -> std::optional<int32_t> {
                    // Inlined here: combatManager::computeSpellDamage GOG 0x5a7890 (Land Mine, power, level)
                    // without a hero or
                    // target. m_effect[level] unchecked (game::SpellEffectAt).
                    const std::optional<int32_t> effect = game::SpellEffectAt(*c.spells, Raw(SpellId::LandMine), level);
                    if (!effect) return H3_REFUSED;
                    const game::SpellInfo& sp = (*c.spells)[Raw(SpellId::LandMine)];
                    return SpellDamageOnTarget(*effect + sp.power * power, Raw(SpellId::LandMine), nullptr, nullptr, c);
                };
                auto heroLevel = [&]() {
                    return adv::SpellExpertise(*hero, Raw(SpellId::LandMine), f.specialTerrain, *c.tables);
                };
                int32_t damage;
                if (c.mapKind < kMapSoD) {
                    std::optional<int32_t> d;
                    if (hero) {
                        const std::optional<int32_t> level = heroLevel();
                        if (!level) return H3_REFUSED;
                        d = landMine(b.spellPower[1], *level);
                    } else {
                        d = landMine(3, 0);
                    }
                    if (!d) return H3_REFUSED;
                    damage = *d;
                } else {
                    damage = k.moatDamage[kTownTower];
                    if (hero) {
                        const std::optional<int32_t> level = heroLevel();
                        if (!level) return H3_REFUSED;
                        const std::optional<int32_t> d = landMine(b.spellPower[1], *level);
                        if (!d) return H3_REFUSED;
                        if (*d > damage) damage = *d;
                    }
                }
                if (!AddObstacle(b, k.landMine.cells, uint8_t(hex), 1, 0, damage, 0, 0x3b, hex, 8, 92))
                    return H3_REFUSED;
            }
        }
        if (c.mapKind > kMapAB || townType != kTownStronghold || f.siege < kSiegeCitadel) return true;
    }
    if (f.landType == Raw(Terrain::Water) && InBoat(f.heroes[0]) && InBoat(f.heroes[1])) {
        for (int32_t hex : k.boatHexes) f.obstacleBits[size_t(hex)] |= kObstacleBlocked;  // the two hulls
        return true;
    }
    const bool fortifiedStronghold = f.siege >= kSiegeCitadel && townType == kTownStronghold;
    // rng: GOG 0x466776 (one CALL for both arms)
    int32_t budget = fortifiedStronghold ? rng.Range(10, 16) : rng.Range(5, 12);
    uint32_t terrainMask = 0, specialMask = 0;
    if (f.specialTerrain != -1)
        specialMask = 1u << (f.specialTerrain & 31);
    else
        terrainMask = 1u << (f.landType & 31);
    // Inlined here: TPickANumber::TPickANumber GOG 0x50c6e0 and TPickANumber::pick GOG 0x50c740 (Picker, this file)
    if (!fortifiedStronghold && rng.Range(1, kPercentMax) <= kLargeObstacleChance)
        budget -= PlaceLargeObstacle(b, terrainMask, specialMask, k, rng) / 2;
    int32_t placed = 0;
    Picker picker(0, kObstacleShapes - 1);
    while (placed < budget) {
        int32_t id;
        for (;;) {
            id = picker.Pick(rng);
            if (id < 0) break;
            const ObstacleShape& s = k.obstacles[size_t(id)];
            if ((s.terrainMask & terrainMask) || (s.specialMask & specialMask)) break;
        }
        if (id < 0) break;
        const std::optional<bool> ok = PlaceRandomObstacle(b, k.obstacles[size_t(id)], int16_t(id), c, rng);
        if (!ok) return H3_REFUSED;
        if (*ok) placed += int32_t(k.obstacles[size_t(id)].cells.size());
    }
    return true;
}

// combatManager::placeAllObstacles GOG 0x466a70: the masks as setupAndLoadObstacles makes them (the magic terrain's
// when there is one, else the terrain's; shl takes the count's low 5 bits), then each drawn shape that fits either
// mask goes to placeObstacle (its result unused) until the picker runs out.
std::optional<bool> PlaceAllObstacles(Battle& b, const StartConstants& k, const CombatContext& c, Random& rng) {
    const BattleField& f = b.field;
    uint32_t terrainMask = 0, specialMask = 0;
    if (f.specialTerrain != -1)
        specialMask = 1u << (f.specialTerrain & 31);
    else
        terrainMask = 1u << (f.landType & 31);
    // Inlined here: TPickANumber::TPickANumber GOG 0x50c6e0 (0, 90) and TPickANumber::pick GOG 0x50c740 (Picker)
    Picker picker(0, kObstacleShapes - 1);
    for (;;) {
        int32_t id;
        for (;;) {
            id = picker.Pick(rng);
            if (id < 0) break;
            const ObstacleShape& s = k.obstacles[size_t(id)];
            if ((s.terrainMask & terrainMask) || (s.specialMask & specialMask)) break;
        }
        if (id < 0) return true;
        if (!PlaceRandomObstacle(b, k.obstacles[size_t(id)], int16_t(id), c, rng)) return H3_REFUSED;
    }
}

// combatManager::open 0x462a20, the battle part.
// host: BattleOpened - Bitmap16Bit::Bitmap16Bit GOG 0x44df70 and combatManager::loadIcons GOG 0x463370 (the
// host: BattleOpened - screen's OpenCombatScreen), TCombatWindow::TCombatWindow GOG 0x4721d0, combatManager::drawFrame
// host: BattleOpened - GOG 0x494440, mouseManager::setPointer GOG 0x50cca0 and showPointer GOG 0x50d5b0 (app/combat.cpp)
std::optional<bool> OpenBattle(Battle& b, const StartInputs& in, LoopInputs& loop, const CombatContext& c, Random& rng,
                               StartGlobals& g, StartTrace* trace) {
    // host: BattleOpened - heroWindowManager::fadeScreen GOG 0x602c50, heroWindowManager::addWindow GOG 0x6023b0,
    // host: BattleOpened - heroWindow::widgetSetStatus GOG 0x5feed0 (the placing side's buttons), heroWindowManager::updateScreen
    // host: BattleOpened - GOG 0x602bd0 and normalDialogTimeOut GOG 0x4f6530 (the tactics help; app/combat.cpp's window).
    // host: BattleOpened - kbChangeMenu GOG 0x4f8180 (g_gameMenu, then its three CheckMenuItem; a visible battle;
    // app/combat.cpp's battleOpened).
    if (!Runs(b)) return H3_REFUSED;
    // host: BattleView::BattleOpened — game::isLocalHuman GOG 0x4ce970 (the placing side's dimmed buttons)
    // host: BattleView::BattleOpened — GameTime::get GOG 0x4f82e0 (g_timers[0] and [8]: app.ui.timers)
    // not ported: memError GOG 0x4f42c0 — TCombatWindow's allocation failing (make_unique throws instead)
    // host: BattleOpening — soundManager::stopAllSamples GOG 0x599d90 (the screen's samples stopped)
    // host: BattleOpening — loadPlaySample GOG 0x59a470 (battle%02d.wav)
    // host: BattleOpened — waitEndSample GOG 0x59a4c0 (the opening sample, 10 s at most)
    // host: BattleOpened — soundManager::startMP3 GOG 0x59acb0 (combat%02d)
    // not called here: CNetMsgHandlerPause::CNetMsgHandlerPause GOG 0x557e30 - open's last step, the host's
    // (app/combat.cpp: h3::net::CombatNetPause from after this to combatManager::close).
    // not called here: CChatManager::pauseTimeOuts GOG 0x554050 and resumeTimeOuts GOG 0x554060 - the host's, around
    // OpenBattle (app/combat.cpp).
    const bool shown = Shown(b);
    // The option is restored only before the visible battle's fade in. HD.UI.CombatMgr.CursorShadowAlwaysOn NOPs the
    // save, the clear and the restore: the option is never touched.
    g.mouseHexCleared = !shown && !mod::Current().hd.cursorShadowAlwaysOn;
    if (shown && mod::SodSp(&mod::Options::SodSp::combatObstacles)) rng.Seed(g.lastSeed);
    if (shown) b.view->BattleOpening(mod::OpeningSoundStream(rng).Range(1, kBattleSounds) - 1);  // battle%02d.wav, the screen fades out
    // loadIcons: the heroes' animation frames; a town type outside 0..8 reads past the wall rows (OorSiegeRow), and
    // initializeArchers past the archer rows.
    b.heroFrameType = {};
    b.heroFrameIndex = {};
    auto stop = [&](OorRead read) {
        g.originalFaults = read == OorRead::Faults;
        return H3_REFUSED;
    };
    const int8_t townType = int8_t(b.field.townType);
    const bool oorTown = b.field.siege > kSiegeNone && (townType < 0 || townType > Raw(TownType::Conflux));
    if (oorTown && in.start->oorSiege[size_t(townType + kSignedByteBias)].icons != OorRead::Runs)
        return stop(in.start->oorSiege[size_t(townType + kSignedByteBias)].icons);
    // The heroes' pictures: a class outside 0..17 reads past the class rows (HeroSpriteRead). The 18 rows name towns
    // 0..8, whose pictures the archives hold.
    for (const game::HeroState* h : b.field.heroes) {
        if (!h || (h->heroClass >= 0 && h->heroClass < kHeroClasses)) continue;
        const int32_t sex = in.heroInfo && h->id >= 0 && size_t(h->id) < in.heroInfo->size()
                                ? (*in.heroInfo)[size_t(h->id)].female
                                : -1;
        const OorRead read = HeroSpriteRead(*in.start, h->heroClass, sex).read;
        if (read != OorRead::Runs) return stop(read);
    }
    if (oorTown && b.field.siege >= kSiegeCitadel &&
        in.start->oorSiege[size_t(townType + kSignedByteBias)].archers != OorRead::Runs)
        return stop(in.start->oorSiege[size_t(townType + kSignedByteBias)].archers);
    InitializeArchers(b, *in.start);
    if (trace) trace->stage = 1;
    if (!InitNonVisualVars(b, in, c, g)) return H3_REFUSED;
    if (trace) trace->stage = 2;
    const size_t obstaclesBefore = b.obstacles.size();
    if (!SetupAndLoadObstacles(b, in, c, rng)) return H3_REFUSED;
    g.combatActive = b.combatCycleType;
    const game::HeroState* left = b.field.heroes[0];
    const game::HeroState* right = b.field.heroes[1];
    const int32_t leftTactics = left ? left->secSkill[Raw(SecondarySkill::Tactics)] : 0;
    const int32_t rightTactics = right ? right->secSkill[Raw(SecondarySkill::Tactics)] : 0;
    b.placementDepth = leftTactics - rightTactics;
    b.tacticsPhase = b.placementDepth != 0 && !b.surrounded;
    // A visible battle: the tactics side's hero (+0x54a4 set: a human's) places only with its tactics flag (+0x48 bit 1).
    const int32_t tacticsSide = rightTactics > leftTactics;
    if (b.tacticsPhase && shown && b.notAi[size_t(tacticsSide)]) {
        const game::HeroState* h = b.field.heroes[size_t(tacticsSide)];
        if (!h) return H3_REFUSED;  // a null hero read
        if (!(h->unk48 & 2)) b.tacticsPhase = 0;
    }
    b.turnNumber = 0;
    b.currentActiveSide = 1;
    b.currentMonSide = 1;
    b.currentMonIndex = 0;
    if (trace) trace->stage = 3;
    const std::optional<bool> lm = UpdateArmyLuckAndMorale(b, loop, c);
    if (!lm) return H3_REFUSED;
    b.waitPhase = 0;
    if (shown) {
        if (b.tacticsPhase) b.currentActiveSide = b.placementDepth <= 0;  // the placing side
        b.view->BattleOpened(mod::ShownStream(rng).Range(1, kCombatMusic));  // the window, the first frame, combat%02d music
    }
    // resetCycleTimers reads the clock (timeGetTime): in a visible battle the time after the fade in.
    ResetCycleTimers(b, shown ? b.view->Time() : loop.now, mod::ShownStream(rng));
    // host: BattleView::InputFlush — inputManager::flush GOG 0x4ec570
    // The flush runs in a quick combat too (L2A-G2-3); resetMouse returns at once in a quick combat.
    if (b.view) b.view->InputFlush();
    if (shown) ResetMouse(b);
    if (shown && b.tacticsPhase) b.view->PlacementHelp(b.playerIds[size_t(b.currentActiveSide)]);
    if (trace) {
        trace->tactics = b.tacticsPhase != 0;
        trace->largeObstacle += b.largeObstacle >= 0;
        trace->deployed += b.stackCount[0] + b.stackCount[1];
        for (size_t i = obstaclesBefore; i < b.obstacles.size(); ++i)
            (b.obstacles[i].ownerSide == 1 ? trace->mines : trace->obstacles) += 1;
        trace->boats = b.field.landType == Raw(Terrain::Water) && InBoat(left) && InBoat(right) && !b.field.siege;
        trace->stage = 4;
    }
    const std::optional<bool> next =
        NextArmy(b, false, loop.heroes, *loop.search, *loop.retreat, *loop.path, c, rng);
    if (!next) return H3_REFUSED;
    if (trace) trace->stage = 5;
    return true;
}

}  // namespace h3::combat

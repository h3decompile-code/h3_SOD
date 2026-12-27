#include "h3/map/newmap_tail.h"

#include <cstring>

#include "h3/game/hero_artifacts.h"
#include "h3/map/map_ids.h"
#include "h3/map/quest_texts.h"
#include "h3/mod/options.h"
#include "h3/mod/sodsp_map.h"

namespace h3::map {

bool StoreRumourText(RumourState& s, const std::string& text) {
    if (text.size() < kRumourTextSize) {
        s.text = text;
        return true;
    }
    const size_t over = text.size() + 1 - kRumourTextSize;  // the bytes past the buffer with the NUL
    // After the flags: 2 padding bytes and the map rumours vector's allocator word (+0x4e646..+0x4e64b), which nothing
    // reads; then the vector's pointers (GF-IO-12).
    if (over > kCannedRumours + kRumourUnusedAfterFlags) return false;
    s.text = text.substr(0, kRumourTextSize);
    for (size_t i = 0; i < over && i < size_t(kCannedRumours); ++i)
        s.cannedUsed[i] = kRumourTextSize + i < text.size() ? uint8_t(text[kRumourTextSize + i]) : 0;
    return true;
}

std::optional<std::string> RumourCString(const RumourState& s) {
    const size_t n = std::strlen(s.text.c_str());
    if (n < kRumourTextSize) return s.text.substr(0, n);
    std::string out = s.text.substr(0, kRumourTextSize);
    for (const uint8_t b : s.cannedUsed) {
        if (b == 0) return out;
        out += char(b);
    }
    return std::nullopt;
}

namespace {

using content::Raw;

constexpr int32_t kMonster = Raw(content::ObjectType::Monster);
constexpr int32_t kHeroObject = Raw(content::ObjectType::Hero);
constexpr int32_t kBoatObject = Raw(content::ObjectType::Boat);
constexpr uint8_t kWater = uint8_t(Raw(content::Terrain::Water));
constexpr int kTerrainCount = content::IdTraits<content::Terrain>::kOriginalCount;  // 10
constexpr int kMerchantSlots = 7;  // the artifact merchants' artifacts
// The starting bonus chosen in the lobby (lobbyBonus): random draws one of the others (gold or a resource when the
// player has no hero).
constexpr int32_t kBonusArtifact = 0, kBonusGold = 1, kBonusResource = 2, kBonusRandom = 3;
constexpr int kWood = Raw(content::Resource::Wood), kMercury = Raw(content::Resource::Mercury),
              kOre = Raw(content::Resource::Ore), kSulfur = Raw(content::Resource::Sulfur),
              kCrystal = Raw(content::Resource::Crystal), kGems = Raw(content::Resource::Gems),
              kGold = Raw(content::Resource::Gold);
constexpr uint16_t kEntrance = 0x1000;
constexpr int kCombinationBits = 12;  // the player's std::bitset<12> (+0xE8)

// genrltxt.txt lines of setSpecialRumour.
constexpr int kLineStatsFirst = 209;     // + category − 6
constexpr int kLineGrailTerrain = 213;
constexpr int kLineGrailSurface = 264;
constexpr int kLineGrailUnderground = 265;
constexpr int kLineComputerName = 469;

const std::string& Line(const std::vector<std::string>* lines, int i) {
    static const std::string kEmpty;
    return lines && size_t(i) < lines->size() ? (*lines)[size_t(i)] : kEmpty;
}

const game::ArtifactInfo& Art(const game::HeroTables& t, int artifact) { return (*t.artifacts)[size_t(artifact)]; }

bool InCombination(const game::CombinationArtifact& c, int part) { return (c.parts[part >> 5] >> (part & 31)) & 1; }

// The "C" locale's strcmpi: equal ignoring the case of A..Z.
bool SameIgnoringCase(const char* a, const char* b) {
    for (;; ++a, ++b) {
        char x = *a, y = *b;
        if (x >= 'A' && x <= 'Z') x = char(x + 0x20);
        if (y >= 'A' && y <= 'Z') y = char(y + 0x20);
        if (x != y) return false;
        if (x == 0) return true;
    }
}

// The cell of NewfullMap at (x, y, z): (size·z + y)·size + x without a check. nullptr: outside the cells.
const MapCell* CellAt(const MapBody& m, int32_t x, int32_t y, int32_t z) {
    const int64_t i = (int64_t(m.size) * z + y) * m.size + x;
    return i >= 0 && i < int64_t(m.cells.size()) ? &m.cells[size_t(i)] : nullptr;
}

// NewmapCell::cellIsTrigger: a hero's or boat's cell has the trigger of the object underneath (visible and its saved
// entrance bit), any other cell its own entrance flag. nullopt: a hero with data −1 or past the heroes, a boat past
// the boats.
std::optional<bool> CellIsTrigger(const MapCell& cell, const AdjacentMonsterContext& c) {
    if (cell.objectType == kHeroObject) {
        if (int32_t(cell.setup) < 0 || cell.setup >= c.heroes->size()) return std::nullopt;
        const game::HeroState& h = (*c.heroes)[cell.setup];
        return h.isVisible != 0 && h.objectBelowFlag != 0;
    }
    if (cell.objectType == kBoatObject) {
        if (cell.setup >= c.boats->size()) return std::nullopt;
        const Boat& b = (*c.boats)[cell.setup];
        return b.obscuring != 0 && b.cellEntrance != 0;
    }
    return (cell.flags & kEntrance) != 0;
}

// NewmapCell::getMapObject: a visible hero's or boat's object type underneath (0 when invisible), else the cell's.
std::optional<int32_t> GetMapObject(const MapCell& cell, const AdjacentMonsterContext& c) {
    if (cell.objectType == kHeroObject) {
        if (int32_t(cell.setup) < 0 || cell.setup >= c.heroes->size()) return std::nullopt;
        const game::HeroState& h = (*c.heroes)[cell.setup];
        return h.isVisible ? h.objectTypeUnder : 0;
    }
    if (cell.objectType == kBoatObject) {
        if (cell.setup >= c.boats->size()) return std::nullopt;
        const Boat& b = (*c.boats)[cell.setup];
        return b.obscuring ? b.cellObjectType : 0;
    }
    return cell.objectType;
}

// The 0x12d-byte rumour buffer: false when the text and its terminator do not fit.
bool PutRumour(RumourState& s, const std::string& text) {
    return StoreRumourText(s, text);
}

}  // namespace

const int32_t kStartingResourcesHuman[5][7] = {{30, 15, 30, 15, 15, 15, 30000},
                                               {20, 10, 20, 10, 10, 10, 20000},
                                               {15, 7, 15, 7, 7, 7, 15000},
                                               {10, 4, 10, 4, 4, 4, 10000},
                                               {0, 0, 0, 0, 0, 0, 0}};
const int32_t kStartingResourcesComputer[5][7] = {{5, 2, 5, 2, 2, 2, 5000},
                                                  {10, 4, 10, 4, 4, 4, 7500},
                                                  {15, 7, 15, 7, 7, 7, 10000},
                                                  {15, 7, 15, 7, 7, 7, 10000},
                                                  {15, 7, 15, 7, 7, 7, 10000}};
const int32_t kStartingResourcesTutorial[7] = {50, 50, 50, 50, 50, 50, 50000};

int ReleaseTavernHeroes(NewMapPlayers& players, std::array<uint8_t, kPlayerCount>& isDead, GameDate& date,
                        std::array<uint8_t, game::kHeroCount>& heroOwner, const std::vector<game::HeroState>& heroes) {
    for (int p = 0; p < kPlayerCount; ++p)
        isDead[size_t(p)] = players[size_t(p)].heroCount == 0 && players[size_t(p)].townCount == 0;
    date.week = 1;
    for (PlayerState& pl : players) {
        for (int32_t& slot : pl.tavernHeroes) {
            const int32_t id = slot;
            if (id < 0) continue;
            if (size_t(id) >= heroes.size() || size_t(id) >= heroOwner.size()) return kNotReproduced;
            if (heroes[size_t(id)].flags & 0x20000u) continue;  // +0x107 & 2
            heroOwner[size_t(id)] = kHeroOwnerNone;
            slot = -1;
        }
    }
    return 0;
}

int GiveArtifactToHero(game::HeroState& h, const game::HeroArtifact& art, bool notify, bool checkWin,
                       OwnedArtifactContext& c, bool* placed) {
    if (placed) *placed = false;
    const game::HeroTables& t = *c.tables;
    if (art.id < 0 || art.id >= game::kArtifactCount) return kNotReproduced;
    const int8_t owner = h.owner;
    const bool player = owner >= 0 && owner < kPlayerCount;
    // game::GiveArtifact models the body and backpack part; it reads the owner only to refuse the branches below.
    h.owner = -1;
    const game::GiveArtifactResult r = game::GiveArtifact(h, art, t, *c.world);
    h.owner = owner;
    if (r == game::GiveArtifactResult::Body) game::LookThrough(h, art.id);  // (without an owner it did not look)
    if (r == game::GiveArtifactResult::NotModelled) return kNotReproduced;
    if (r == game::GiveArtifactResult::None) return 0;  // neither the body nor the backpack took it
    if (placed) *placed = true;
    const game::ArtifactInfo& info = Art(t, art.id);
    if (r == game::GiveArtifactResult::Body && (c.world->rus || c.world->mapKind >= 2) && info.partOfCombo != -1 &&
        player) {
        const int32_t combo = info.partOfCombo;
        if (combo < 0 || combo >= game::kCombinationArtifactCount) return kNotReproduced;
        uint32_t missing[game::kArtifactSetWords];
        std::memcpy(missing, t.combinations[combo].parts, sizeof missing);
        for (const game::HeroArtifact& a : h.bodyArtifacts) {
            if (a.id == -1) continue;
            if (a.id < 0 || a.id >= game::kArtifactCount) return kNotReproduced;  // bitset::set throws
            missing[a.id >> 5] &= ~(1u << (a.id & 31));
        }
        bool any = false;
        for (uint32_t m : missing) any = any || m != 0;
        if (!any) {
            if (combo >= kCombinationBits) return kNotReproduced;
            if (notify) {
                if (c.localPlayer < 0) return kNotReproduced;  // the caller does not know the local player
                const PlayerState& pl = (*c.players)[size_t(owner)];
                bool assemble;
                if (owner == c.localPlayer && !((pl.combinations >> combo) & 1)) {
                    if (!c.askAssembly) return kNotReproduced;
                    assemble = c.askAssembly(t.combinations[combo].id);
                } else {
                    assemble = pl.human == 0;
                }
                if (assemble && !game::AssembleCombination(h, combo, -1, t, *c.world)) return kNotReproduced;
            }
            (*c.players)[size_t(owner)].combinations |= 1u << combo;
        }
    }
    if (info.comboIndex != -1 && player) {
        if (info.comboIndex < 0 || info.comboIndex >= kCombinationBits) return kNotReproduced;
        (*c.players)[size_t(owner)].combinations |= 1u << info.comboIndex;
    }
    if (checkWin && c.checkArtifactWin) {
        const int won = c.checkArtifactWin();
        if (won == 1) {  // met: checkEndGame(0) (GOG 0x4e338d)
            if (!c.checkEndGame || c.checkEndGame() != 0) return kNotReproduced;
        } else if (won != 0) {
            return kNotReproduced;
        }
    } else if (checkWin) {
        // checkForArtifactWin: the campaign cases check the active player's heroes; the "acquire artifact" victory
        // (type 0) does for an active player who is alive. Either may win the game (checkEndGame).
        const int32_t big = c.bigCampaignIndex;
        const int8_t map = c.campaignMapIndex;
        if ((big == 7 && map == 1) || (big == 18 && (map == 8 || map == 9))) return kNotReproduced;
        if (c.header->VictoryType() == 0 && c.activePlayerSet) {
            if (c.currentPlayer < 0 || c.currentPlayer >= kPlayerCount) return kNotReproduced;
            if (!(*c.isDead)[size_t(c.currentPlayer)]) return kNotReproduced;
        }
    }
    return 0;
}

void RemoveArtifact(game::HeroState& h, int slot, const game::HeroTables& t) {
    const int32_t id = h.bodyArtifacts[slot].id;
    if (id == -1) return;
    const game::ArtifactInfo& info = Art(t, id);
    const game::HeroConstants& k = *t.constants;
    bool spells = false;
    if (info.comboIndex != -1) {
        const game::CombinationArtifact& combo = t.combinations[info.comboIndex];
        bool first = false;
        for (int part = 0; part < game::kArtifactCount; ++part) {
            if (!InCombination(combo, part)) continue;
            for (int s = 0; s < game::kPrimarySkillCount; ++s)
                h.primarySkill[s] = int8_t(uint8_t(h.primarySkill[s]) - uint8_t(k.artifactPrimary[part][s]));
            if (!spells) spells = Art(t, part).grantsSpells != 0;
            const int32_t pos = Art(t, part).position;
            if (pos != info.position || first)
                --h.blockedSlots[pos];
            else
                first = true;
        }
    }
    h.bodyArtifacts[slot] = game::HeroArtifact{};
    for (int s = 0; s < 4; ++s) h.primarySkill[s] = int8_t(uint8_t(h.primarySkill[s]) - uint8_t(k.artifactPrimary[id][s]));
    if (spells || info.grantsSpells) game::UpdateAvailableSpells(h, t);
}

int Campaign14Artifacts(bool campaign, int32_t bigCampaignIndex, int8_t campaignMapIndex,
                        std::vector<game::HeroState>& heroes, OwnedArtifactContext& c) {
    constexpr int kHero = 45, kSlot = 17, kArtifact = 129;
    if (!campaign || bigCampaignIndex != 14) return 0;
    game::HeroState& h = heroes[kHero];
    if (h.bodyArtifacts[kSlot].id != -1) RemoveArtifact(h, kSlot, *c.tables);
    if (campaignMapIndex != 2) return 0;
    return GiveArtifactToHero(h, game::HeroArtifact{kArtifact, -1}, false, false, c);
}

int GiveStartingBonuses(StartingBonusContext& c) {
    NewMapPlayers& players = *c.players;
    Random& rng = *c.rng;
    if (c.difficulty < 0 || c.difficulty > 4) return kNotReproduced;
    for (int p = 0; p < kPlayerCount; ++p) {
        if ((*c.isDead)[size_t(p)]) continue;
        PlayerState& pl = players[size_t(p)];
        const int32_t* row;
        if (!pl.human) {
            pl.aiType = rng.Range(0, 2);
            // SoD_SP's LoHook 0x4bfee3: the map's AI tactic (mapInfo slot +0x04) over the roll.
            if (mod::SodSpLoaded() && c.give.header)
                pl.aiType = mod::SodSpMapAiType(pl.aiType, c.give.header->I32(kSlotOffset + kSlotSize * size_t(p) + 4));
            row = kStartingResourcesComputer[c.difficulty];
        } else {
            pl.aiType = 3;
            row = c.tutorial ? kStartingResourcesTutorial : kStartingResourcesHuman[c.difficulty];
        }
        std::memcpy(pl.resources.data(), row, sizeof pl.resources);
        if (!c.campaign) {
            int32_t bonus = c.lobbyBonus[size_t(p)];
            if (bonus == kBonusRandom) bonus = rng.Range(pl.heroes[0] != -1 ? kBonusArtifact : kBonusGold, kBonusResource);
            (*c.bonus)[size_t(p)] = uint8_t(bonus);
            if (bonus == kBonusArtifact) {
                int32_t hero = c.startingHero[size_t(p)];
                if (hero == -1) hero = pl.heroes[0];
                if (hero != -1) {
                    if (hero < 0 || size_t(hero) >= c.heroes->size()) return kNotReproduced;
                    const std::optional<int32_t> art = RandomArtifactOfLevel(kArtClassTreasure, *c.random);
                    if (!art) return kNotReproduced;
                    if (GiveArtifactToHero((*c.heroes)[size_t(hero)], game::HeroArtifact{*art, -1}, true, true, c.give) ==
                        kNotReproduced)
                        return kNotReproduced;
                }
            } else if (bonus == kBonusGold) {
                pl.resources[kGold] += rng.Range(5, 10) * 100;
            } else if (bonus == kBonusResource) {
                const int32_t r = rng.Range(3, 6);
                using TT = content::TownType;
                switch (uint32_t(c.townType[size_t(p)])) {
                case Raw(TT::Castle):
                case Raw(TT::Necropolis):
                case Raw(TT::Stronghold):
                case Raw(TT::Fortress): {
                    const int32_t v = rng.Range(5, 10);
                    pl.resources[kWood] += v;
                    pl.resources[kOre] += v;
                    break;
                }
                case Raw(TT::Rampart): pl.resources[kCrystal] += r; break;
                case Raw(TT::Tower): pl.resources[kGems] += r; break;
                case Raw(TT::Inferno):
                case Raw(TT::Conflux): pl.resources[kMercury] += r; break;
                case Raw(TT::Dungeon): pl.resources[kSulfur] += r; break;
                default: break;
                }
            }
        }
        if (c.handicap[size_t(p)] != 0) {
            const double f = c.handicap[size_t(p)] == 1 ? kHandicapFactor1 : kHandicapFactor2;
            for (int32_t& v : pl.resources) v = int32_t(double(v) * f);  // _ftol: truncation
        }
    }
    return 0;
}

int FindAdjacentMonster(const CellPoint& pos, const CellPoint& ignore, const AdjacentMonsterContext& c,
                        CellPoint* found) {
    const int32_t x = pos.x, y = pos.y, z = pos.z;
    const int32_t xMin = x - 1 < 1 ? 0 : x - 1, yMin0 = y - 1 < 1 ? 0 : y - 1;
    const int32_t xEnd = c.mapWidth <= x + 2 ? c.mapWidth : x + 2, yEnd = c.mapHeight <= y + 2 ? c.mapHeight : y + 2;
    const MapCell* centre = CellAt(*c.body, x, y, z);
    if (!centre) return kNotReproduced;
    const bool water = centre->terrain == kWater;
    int32_t yMin = yMin0;
    const std::optional<bool> trigger = CellIsTrigger(*centre, c);
    if (!trigger) return kNotReproduced;
    if (*trigger) {
        const std::optional<int32_t> type = GetMapObject(*centre, c);
        if (!type || *type < 0 || size_t(*type) >= c.types->size()) return kNotReproduced;
        if (!(*c.types)[size_t(*type)].exitTop) yMin = y;
    }
    for (int32_t cx = xMin; cx < xEnd; ++cx) {
        for (int32_t cy = yMin; cy < yEnd; ++cy) {
            const MapCell* cell = CellAt(*c.body, cx, cy, z);
            if (!cell) return kNotReproduced;
            if (cell->objectType != kMonster || !(cell->flags & kEntrance) || (cell->terrain == kWater) != water) continue;
            if (cx == ignore.x && cy == ignore.y && ((z ^ ignore.z) & kPointZMask) == 0) continue;
            if (found) *found = CellPoint{cx, cy, z};
            return 1;
        }
    }
    return 0;
}

int SetupAdjacentMonsters(AdjacentMonsterContext& c) {
    MapBody& m = *c.body;
    const CellPoint ignore{0xff, 0xff, 0xf};  // the third argument: x and y 0xFF, z 0xF (its other bits are stack bits)
    const int32_t levels = int32_t(m.underground) + 1;
    for (int32_t z = 0; z < levels; ++z) {
        for (int32_t x = 0; x < c.mapWidth; ++x) {
            for (int32_t y = 0; y < c.mapHeight; ++y) {
                const int r = FindAdjacentMonster(CellPoint{x, y, z}, ignore, c);
                if (r == kNotReproduced) return kNotReproduced;
                const int64_t i = (int64_t(c.mapHeight) * z + y) * c.mapWidth + x;  // H3TileVision::GetTile
                // Inlined here: getMapExtraPtr GOG 0x4f79e0 (the index above)
                if (i < 0 || size_t(i) * 2 + 1 >= m.tileVision.size()) return kNotReproduced;
                uint8_t& hi = m.tileVision[size_t(i) * 2 + 1];
                hi = r ? uint8_t(hi | 1) : uint8_t(hi & ~1);
            }
        }
    }
    return 0;
}

int SetCannedRumour(RumourContext& c) {
    RumourState& s = *c.state;
    int n = 0;
    for (uint8_t u : s.cannedUsed) n += u == 0;
    if (n == 0) {
        s.cannedUsed.fill(0);
        n = kCannedRumours;
    }
    const int r = c.rng->Range(1, n);
    int k = 0;
    for (int i = 0; i < kCannedRumours; ++i) {
        if (s.cannedUsed[size_t(i)] == 0) ++k;
        if (k != r) continue;
        s.cannedUsed[size_t(i)] = 1;
        // HD.Fix.Crit.Tavern.Rumors (LoHook 0x4ccc40, handler HD_SOD 0x01048290): the text of the rumour marked used
        // (index i), an empty one past the table or for a missing line.
        if (mod::Current().hd.fixTavernRumours) {
            if (i != r) mod::NoteChange("HD.Fix.Crit.Tavern.Rumors");
            static const std::string kEmpty;
            return PutRumour(s, size_t(i) < c.canned->size() ? (*c.canned)[size_t(i)] : kEmpty) ? 0 : kNotReproduced;
        }
        // [0x696dec + 4r]: r = 256 (all 256 free and the last drawn) reads the dword after the table, unused .bss
        // (0 in the image): strcpy from NULL, the original faults.
        if (r >= kCannedRumours || size_t(r) >= c.canned->size()) return kNotReproduced;
        return PutRumour(s, (*c.canned)[size_t(r)]) ? 0 : kNotReproduced;
    }
    return 0;
}

int SetMapRumour(RumourContext& c) {
    std::vector<Rumor>& rumours = *c.mapRumours;
    if (rumours.empty()) return SetCannedRumour(c);
    size_t n = 0;
    for (const Rumor& r : rumours) n += r.used == 0;
    if (n == 0) {
        for (Rumor& r : rumours) r.used = 0;
        n = rumours.size();
    }
    const int r = c.rng->Range(1, int(n));
    int k = 0;
    for (Rumor& rumour : rumours) {
        if (rumour.used == 0) ++k;
        if (k != r) continue;
        rumour.used = 1;
        return PutRumour(*c.state, rumour.text) ? 0 : kNotReproduced;
    }
    return 0;
}

int SetSpecialRumour(RumourContext& c) {
    Random& rng = *c.rng;
    const int r1 = rng.Range(1, 100);
    const GameDate& d = c.date;
    const int16_t day = int16_t(uint16_t((uint16_t(d.month * 4 + d.week) - 5) * 7 + d.day));
    if (r1 < 80 && day > 1) {
        // value[8] and index[8] are setSpecialRumour's locals: they keep what the previous attempt left (sorted).
        // m_numPlayers 9 or 10 from a save (OORR-Q7-5): value[8..9] / index[8..9] land in the frame's unused bytes
        // (value[] at ebp-0x38, index[] at ebp-0x10; ebp-0x18..-0x11 and ebp-8, -7 hold no other local of 0x4cd170).
        constexpr int kFrameSlots = kPlayerCount + 2;
        int32_t values[kFrameSlots];
        int8_t order[kFrameSlots];
        bool frameKnown = false;
        for (int attempt = 0; attempt < 200; ++attempt) {
            const int32_t category = rng.Range(6, 9);
            // getCategoryStats over playerCount players, then sortStats.
            // Inlined here: sortStats GOG 0x5df160 (the exchange sort below)
            const int count = c.playerCount;
            // <= 1: value[1] is the frame's leftover; >= 11: the writes reach the saved player pointer and beyond.
            if (count < 2 || count > kFrameSlots) return kNotReproduced;
            for (int p = 0; p < count; ++p) {
                order[p] = int8_t(p);
                // m_playerDisabled[8], [9]: the low and high bytes of the date's day word (game+0x1f63e).
                const uint8_t dead = p < kPlayerCount ? c.isDead[size_t(p)] : uint8_t(c.date.day >> (8 * (p - kPlayerCount)));
                if (dead) {
                    values[p] = -1;
                    continue;
                }
                // No case for 9: the value stays what the previous attempt's sort left there; on the first attempt
                // it is the frame's uninitialized stack (given by uninitializedStats for the 8 slots, else not
                // reproduced; slots 8 and 9 are never given).
                if (category == 9) {
                    if (attempt == 0 && p >= kPlayerCount) return kNotReproduced;
                    if (attempt == 0 && !frameKnown) {
                        const std::optional<std::array<int32_t, kPlayerCount>> f =
                            c.uninitializedStats ? c.uninitializedStats() : std::nullopt;
                        if (!f) return kNotReproduced;
                        std::memcpy(values, f->data(), sizeof values);
                        frameKnown = true;
                        // the slots before p were set above (the dead ones -1)
                        for (int q = 0; q < p; ++q)
                            if (c.isDead[size_t(q)]) values[q] = -1;  // q < p < 8 here
                    }
                    continue;
                }
                const std::optional<int32_t> v = c.categoryStat(category, p);
                if (!v) return kNotReproduced;
                values[p] = *v;
            }
            for (int i = 0; i < count - 1; ++i)
                for (int j = i + 1; j < count; ++j)
                    if (values[i] < values[j]) {
                        std::swap(values[i], values[j]);
                        std::swap(order[i], order[j]);
                    }
            if (values[0] == values[1]) continue;
            int32_t leader = order[0];
            if (leader > kPlayerCount - 1 || leader < 0) leader = 0;
            PlayerState& pl = (*c.players)[size_t(leader)];
            if (!std::memchr(pl.name.data(), 0, pl.name.size())) return kNotReproduced;
            const bool copy = pl.human ? SameIgnoringCase(pl.name.data(), c.humanPlayerName)
                                         : SameIgnoringCase(pl.name.data(), Line(c.general, kLineComputerName).c_str());
            if (copy) {
                if (pl.owner < 0 || pl.owner >= kPlayerCount) return kNotReproduced;
                const std::string& color = c.playerColors[size_t(pl.owner)];
                if (color.size() >= pl.name.size()) return kNotReproduced;
                std::memcpy(pl.name.data(), color.c_str(), color.size() + 1);  // strcpy: the bytes after it stay
            }
            if (pl.name[0] >= 'a' && pl.name[0] <= 'z') pl.name[0] = char(pl.name[0] - 0x20);
            const std::optional<std::string> text =
                FormatText(Line(c.general, kLineStatsFirst + category - 6), {pl.name.data()});
            if (!text || !PutRumour(*c.state, *text)) return kNotReproduced;
            return 0;
        }
    }
    if (!c.grail.present) return SetCannedRumour(c);
    std::optional<std::string> text;
    if (rng.Range(1, 100) <= 50) {
        const double x = double(c.grail.x), size = double(c.mapSize);
        const int dir = x < size * 0.33 ? 7 : x > size * 0.66 ? 3 : 8;
        text = FormatText(Line(c.general, c.grail.z == 0 ? kLineGrailSurface : kLineGrailUnderground),
                          {c.directions[size_t(dir)]});
    } else {
        // H3AdventureManager::GetMapItem: the position as 10-bit x, y and 4-bit z; an invalid one gives cell 0.
        // Inlined here: advManager::getCell GOG 0x412bd0
        const int32_t x = int32_t(int16_t(uint16_t(c.grail.x << 6))) >> 6;
        const int32_t y = int32_t(int16_t(uint16_t(c.grail.y << 6))) >> 6;
        const int32_t z = int32_t(int16_t(uint16_t((c.grail.z & kPointZMask) << 12))) >> 12;
        const bool valid = x >= 0 && x < c.mapWidth && y >= 0 && y < c.mapHeight;
        const MapCell* cell = valid ? CellAt(*c.body, x, y, z) : (c.body->cells.empty() ? nullptr : &c.body->cells[0]);
        if (!cell) return kNotReproduced;
        const int8_t terrain = int8_t(cell->terrain);
        if (terrain < 0 || terrain >= kTerrainCount) return kNotReproduced;
        text = FormatText(Line(c.general, kLineGrailTerrain), {c.terrains[size_t(terrain)]});
    }
    if (!text || !PutRumour(*c.state, *text)) return kNotReproduced;
    return 0;
}

int SetNewMapRumour(RumourContext& c) {
    const int r = c.rng->Range(1, 100);
    if (r < 33) return SetCannedRumour(c);
    if (r < 66) return SetMapRumour(c);
    return SetSpecialRumour(c);
}

int NewMapEnd(NewMapEndContext& c) {
    if (c.campaign && c.giveCrossoverArtifacts() == kNotReproduced) return kNotReproduced;
    if (SetupAdjacentMonsters(c.adjacent) == kNotReproduced) return kNotReproduced;
    if (SetNewMapRumour(c.rumour) == kNotReproduced) return kNotReproduced;
    static const int32_t kLevels[kMerchantSlots] = {kArtClassTreasure, kArtClassTreasure, kArtClassTreasure, kArtClassMinor,
                                                    kArtClassMinor,    kArtClassMinor,    kArtClassMajor};
    for (int k = 0; k < kMerchantSlots; ++k) {
        const std::optional<int32_t> art = RandomArtifactOfLevel(kLevels[k], *c.random);
        if (!art) return kNotReproduced;
        (*c.merchant)[size_t(k)] = *art;
    }
    return 0;
}

}  // namespace h3::map

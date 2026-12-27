#include "h3/adv/new_day.h"

#include <cmath>
#include <cstring>

#include "h3/adv/adv_ids.h"
#include "h3/game/player_did.h"
#include "h3/map/player_record.h"


namespace h3::adv {

const std::array<int32_t, 4> kMysticismPoints = {1, 2, 3, 4};

namespace {
constexpr float kLevelFactor = 0.05f;  // 0x63eae4 (0x63dac4)
constexpr uint32_t kShipyardType = content::Raw(content::ObjectType::Shipyard);
constexpr int32_t kTower = content::Raw(content::TownType::Tower);
constexpr int32_t kNecropolis = content::Raw(content::TownType::Necropolis);

bool Has(uint64_t mask, int bit) { return (mask >> bit) & 1; }
int32_t Ftol(double v) { return int32_t(int64_t(std::trunc(v))); }

// A worn artifact, or worn as a part of a worn combination (the combination's id from the parts' table entry).
bool WornOrInCombination(const game::HeroState& h, int32_t artifact, const game::HeroTables& t) {
    for (const game::HeroArtifact& a : h.bodyArtifacts)
        if (a.id == artifact) return true;
    const int32_t combo = (*t.artifacts)[size_t(artifact)].partOfCombo;
    return combo != -1 && game::WearsArtifact(h, t.combinations[combo].id, t);
}
}  // namespace

std::optional<int32_t> MaxSpellPoints(const game::HeroState& h, const game::HeroTables& t) {
    const int8_t kn = h.primarySkill[3];
    // Inlined here: hero::getPrimarySkill GOG 0x5bde40 (knowledge: past 99 is 99, not above 0 is 1)
    const int32_t knowledge = kn > 99 ? 99 : (kn <= 0 ? 1 : kn);
    const std::optional<double> power = game::IntelligencePower(h, t);
    if (!power) return std::nullopt;
    return Ftol(*power * double(float(knowledge * 10)));
}

bool ResetVisibility(int32_t x, int32_t y, int32_t z, int32_t player, int32_t radius, map::TownWorld& w) {
    uint16_t mask = 0x100;
    if (player >= 0 && player < game::kPlayerCount) {
        const int8_t team = int8_t(w.header->U8(0x0d + size_t(player)));
        for (int i = 0; i < game::kPlayerCount; ++i)
            if (int8_t(w.header->U8(0x0d + size_t(i))) == team) mask = uint16_t(mask | (1u << i));
    }
    const double limit = double(radius) + w.constants->visionMargin;
    map::ShroudRecord record;
    record.player = w.currentPlayer;
    const int32_t x0 = x - radius < 0 ? 0 : x - radius;
    const int32_t x1 = w.mapWidth < x + radius + 1 ? w.mapWidth : x + radius + 1;
    const int32_t y0 = y - radius < 0 ? 0 : y - radius;
    const int32_t y1 = w.mapHeight < y + radius + 1 ? w.mapHeight : y + radius + 1;
    std::vector<uint8_t>& vision = w.body->tileVision;
    for (int32_t yy = y0; yy < y1; ++yy) {
        const int32_t dy = y - yy;
        for (int32_t xx = x0; xx < x1; ++xx) {
            const int32_t dx = x - xx;
            const int32_t d2 = int32_t(uint32_t(dx) * uint32_t(dx) + uint32_t(dy) * uint32_t(dy));
            if (!(std::sqrt(double(d2)) <= limit)) continue;
            // Inlined here: getMapExtraPtr GOG 0x4f79e0
            const int64_t index = (int64_t(w.mapHeight) * z + yy) * w.mapWidth + xx;
            if (index < 0 || uint64_t(index) * 2 + 2 > vision.size()) return false;
            uint8_t* tile = &vision[size_t(index) * 2];
            const uint16_t before = uint16_t(tile[0] | tile[1] << 8);
            const uint16_t after = uint16_t(before & mask);
            if (before == after) continue;
            map::ShroudEntry e;
            e.x = uint16_t(xx & 0x3ff);
            e.yz = uint16_t((yy & 0x3ff) | (z & 0xf) << 10);
            e.before = before;
            e.after = after;
            record.entries.push_back(e);
            tile[0] = uint8_t(after);
            tile[1] = uint8_t(after >> 8);
        }
    }
    if (record.entries.empty()) return true;
    if (w.playRecords) {  // during play the records follow the others of the game (see SetVisibility)
        map::PlayRecord r;
        r.player = record.player;
        r.shroud = std::move(record);
        w.playRecords->push_back(std::move(r));
    } else {
        w.records->push_back(std::move(record));
    }
    return true;
}

std::optional<bool> GrowCoverOfDarkness(map::TownWorld& w) {
    bool any = false;
    for (const game::TownState& t : *w.towns) {
        if (t.type != kNecropolis || !Has(t.built, kCoverOfDarkness)) continue;
        if (!ResetVisibility(t.x, t.y, t.z, t.owner, 20, w)) return std::nullopt;
        any = true;
    }
    return any;
}

int ResetAllPlayerVisibility(map::NewMapGame& g, map::TownWorld& w, const game::HeroTables& t,
                             const game::HeroLevelConstants& lc) {
    for (const game::HeroState& h : g.heroes) {
        if (uint8_t(h.owner) == 0xFF) continue;
        const std::optional<int32_t> radius = game::ScoutingRadius(h, t, lc);
        if (!radius) return map::kNotReproduced;
        if (!map::SetVisibility(h.x, h.y, h.z, h.owner, *radius, false, w)) return map::kNotReproduced;
    }
    for (const game::TownState& town : g.towns) {
        const int32_t radius = town.type == kTower && Has(town.built, kLookoutTower) ? 20 : 5;
        if (uint8_t(town.owner) == 0xFF) continue;
        if (!map::SetVisibility(town.x, town.y, town.z, town.owner, radius, false, w)) return map::kNotReproduced;
        if (g.date.day == 1 && g.date.week == 1 && g.date.month == 1 && town.type == kTower &&
            Has(town.built, kGrailBuilding)) {
            if (!map::SetVisibility(w.mapWidth / 2, w.mapHeight / 2, 0, town.owner, w.mapWidth, false, w))
                return map::kNotReproduced;
            if (g.map.map.body.underground + 1 > 1 &&
                !map::SetVisibility(w.mapWidth / 2, w.mapHeight / 2, 1, town.owner, w.mapWidth, false, w))
                return map::kNotReproduced;
        }
    }
    const map::MapObjects& s = g.map.map.objects;
    for (const map::Mine& m : s.mines)
        if (int8_t(m.owner) != -1 && !map::SetVisibility(m.x, m.y, m.z, int8_t(m.owner), 3, false, w))
            return map::kNotReproduced;
    for (const map::Dwelling& d : s.dwellings)
        if (int8_t(d.owner) != -1 && !map::SetVisibility(d.x, d.y, d.z, int8_t(d.owner), 3, false, w))
            return map::kNotReproduced;
    for (const map::Garrison& gr : s.garrisons)
        if (int8_t(gr.owner) != -1 && !map::SetVisibility(gr.x, gr.y, gr.z, int8_t(gr.owner), 3, false, w))
            return map::kNotReproduced;
    const map::MapBody& body = g.map.map.body;
    const int levels = body.underground + 1;
    for (int z = 0; z < levels; ++z)
        for (int32_t y = 0; y < w.mapHeight; ++y)
            for (int32_t x = 0; x < w.mapWidth; ++x) {
                const size_t i = (size_t(body.size) * size_t(z) + size_t(y)) * size_t(body.size) + size_t(x);
                if (i >= body.cells.size()) return map::kNotReproduced;
                const map::MapCell& c = body.cells[i];
                if (!((c.flags >> 8) & (cell_flag::kTrigger >> 8)) || uint32_t(c.objectType) != kShipyardType) continue;
                const uint8_t owner = uint8_t(c.setup);
                if (owner == 0xFF) continue;
                if (!map::SetVisibility(x, y, z, int8_t(owner), 3, false, w)) return map::kNotReproduced;
            }
    return 0;
}

bool IsHumanTeam(int32_t team, const map::MapHeader& h, const map::NewMapPlayers& players) {
    if (team < 0) return false;
    // Inlined here: game::isHuman GOG 0x4ce940 (its out-of-range clamp to 0 never applies: p is 0..7).
    for (int p = 0; p < 8; ++p)
        if (int8_t(h.U8(0x0d + size_t(p))) == team && players[size_t(p)].human != 0) return true;
    return false;
}

std::optional<int32_t> SpellPointsRestored(const game::HeroState& h, const game::HeroTables& t,
                                           const game::HeroLevelConstants* levels) {
    const int8_t level = h.secSkill[8];  // Mysticism
    // g_mysticismBonuses[level] unchecked: a hacked level reads the exe's data around the table (the window).
    int32_t points = 0;
    if (level >= 0 && level <= 3)
        points = kMysticismPoints[size_t(level)];
    else if (levels)
        points = levels->mysticism[level + 128];
    else
        return std::nullopt;
    if (level > 0) {
        if (h.id < 0 || size_t(h.id) >= t.specialties->size()) return std::nullopt;
        const game::HeroSpecialty& sp = (*t.specialties)[size_t(h.id)];
        if (sp.type == 0 && sp.bonusId == 8)
            points = Ftol((double(float(h.level)) * double(kLevelFactor) + 1.0) * double(float(points))) + 1;
    }
    if (WornOrInCombination(h, 0x49, t)) points += 1;
    if (WornOrInCombination(h, 0x4a, t)) points += 2;
    if (WornOrInCombination(h, 0x4b, t)) points += 3;
    return points;
}

int PerDay(map::NewMapGame& g, NewDayContext& c) {
    const game::Doing doing(game::Did::kNewDay);
    const game::HeroTables& t = *c.tables;
    ++g.date.day;
    if (!c.holdWeekMonth) {
        if (g.date.day > 7) {
            g.date.day = 1;
            const int r = c.perWeek ? c.perWeek() : c.week ? PerWeek(g, *c.week) : map::kNotReproduced;
            if (r != 0) return map::kNotReproduced;
        }
        if (g.date.week > 4) {
            g.date.week = 1;
            const int r = c.perMonth ? c.perMonth() : c.week ? PerMonth(g, *c.week) : map::kNotReproduced;
            if (r != 0) return map::kNotReproduced;
        }
    }
    const map::MapHeader& h = g.map.header;
    for (game::TownState& town : g.towns) {
        if (g.difficulty >= 2) {
            town.builtThisTurn = 0;
            continue;
        }
        int32_t team = town.owner;
        if (team >= 0) team = int8_t(h.U8(0x0d + size_t(team)));
        if (IsHumanTeam(team, h, g.players) || town.builtThisTurn == 0) town.builtThisTurn = 0;
        else --town.builtThisTurn;
    }
    // The heroes' daily fields, by their offsets in the record.
    for (game::HeroState& hero : g.heroes) {
        uint8_t b[game::kHeroStateSize];
        game::HeroToBytes(hero, b);
        uint32_t flags;
        std::memcpy(&flags, b + 0x105, 4);
        flags &= 0xfffdfffeu;
        std::memcpy(b + 0x105, &flags, 4);
        const int32_t none = -1;
        for (size_t off : {0x10eu, 0x112u, 0x116u, 0x129u}) std::memcpy(b + off, &none, 4);
        b[0x10d] = 0;
        const std::string bio = hero.biography;
        game::HeroFromBytes(b, hero);
        hero.biography = bio;
    }
    map::TownWorld w;
    w.constants = c.townConstants;
    w.header = &g.map.header;
    w.body = &g.map.map.body;
    w.mapWidth = g.map.scenario.mapWidth;
    w.mapHeight = g.map.scenario.mapHeight;
    w.dwellings = &g.map.map.objects.dwellings;
    w.players = &g.playerTowns;
    w.records = &g.shroudRecords;
    w.playRecords = &g.playRecords;  // during play the shroud records follow the game's others
    w.currentPlayer = uint8_t(c.currentPlayer);
    w.replaying = c.replaying;
    w.heroes = &g.heroes;
    w.towns = &g.towns;
    const std::optional<bool> covered = GrowCoverOfDarkness(w);
    if (!covered) return map::kNotReproduced;
    if (*covered && ResetAllPlayerVisibility(g, w, t, *c.levelConstants) != 0) return map::kNotReproduced;
    if (g.date.day == 1) {
        for (game::TownState& town : g.towns) {
            if (town.type == 1 && Has(town.builtIncluded, kMysticPond)) {
                static const int32_t kPondResources[4] = {1, 3, 4, 5};  // 0x63e668 (0x63d648)
                town.mysticPondType = kPondResources[g.rng.Range(0, 3)];
                town.mysticPondCount = int8_t(g.rng.Range(1, 4));
            } else {
                town.mysticPondType = -1;
                town.mysticPondCount = 0;
            }
        }
    }
    EconomyContext ec = EconomyOf(g, t.specialties, c.levelConstants);
    if (CalculateProduction(ec) != 0) return map::kNotReproduced;
    AddIncomeToResources(ec.game);
    // Inlined here: VictoryConditionStruct::checkForTotalResources GOG 0x5f1c80 (mapInfo +0x30: type 2, +0x32 also for
    // computers, +0x40 resource, +0x44 amount; met: +0x78 = 1, +0x79 = the local position). The original reads
    // m_playerDisabled[g_netLocalGamePos] (game +0x1f636 + pos), the team byte mapInfo +0x0d + pos (pos >= 0) and the
    // resources of g_currentPlayer. In nextPlayer's perDay g_netLocalGamePos is 8 (the loop's end) and g_currentPlayer the
    // player whose turn ended (GF-GAME-13): m_playerDisabled[8] is the low byte of the day word (game +0x1f63e), just
    // incremented above (1..7 on any ordinary date), so the check is skipped; only a day word of 0xffff (0 now) reaches
    // the team byte +0x15 (the header's hole), the previous player's resources and the winner 8.
    if (h.U8(0x30) == 2 && c.activePlayer) {
        const int32_t pos = c.currentPlayer;
        const int32_t rec = c.currentRecord >= 0 ? c.currentRecord : pos;
        // game +0x1f63e..+0x1f643 (positions 8..13): the day, week and month words' bytes, little-endian
        const uint16_t words[] = {g.date.day, g.date.week, g.date.month};
        uint8_t disabled;
        if (pos >= 0 && pos <= kLastPlayer) {
            disabled = g.isDead[size_t(pos)];
        } else if (pos > kLastPlayer && size_t(pos - kLastPlayer - 1) < sizeof words) {
            uint8_t bytes[sizeof words];
            std::memcpy(bytes, words, sizeof words);
            disabled = bytes[size_t(pos - kLastPlayer - 1)];
        } else {
            return map::kNotReproduced;  // other game bytes (not modelled here)
        }
        if (disabled == 0) {
            if (rec < 0 || rec > kLastPlayer) return map::kNotReproduced;
            // isHumanAlly(pos): getTeam's sign-extended team byte (pos itself when negative); pos <= 13 stays in the
            // header (+0x0d..+0x1a).
            const int32_t team = pos < 0 ? pos : int32_t(int8_t(h.U8(0x0d + size_t(pos))));
            if (IsHumanTeam(team, h, g.players) || h.U8(0x32) != 0) {
                const int32_t type = h.I32(0x40);
                int32_t have = 0;
                if (type >= 0 && type <= kLastResource) {
                    have = g.players[size_t(rec)].resources[size_t(type)];
                } else {
                    // QR-Q8-1: m_resources[type] unchecked (GOG 0x5f1d13), as game::CheckForTotalResources.
                    const std::optional<int32_t> v = map::PlayerRecordDword(
                        rec, int64_t(map::kRecordResources) + int64_t(sizeof(int32_t)) * type);
                    if (!v) return map::kNotReproduced;
                    have = *v;
                }
                if (h.I32(0x44) <= have) {
                    g.map.header.SetU8(0x79, uint8_t(pos));
                    g.map.header.SetU8(0x78, 1);
                    if (!c.checkEndGame || c.checkEndGame() != 0) return map::kNotReproduced;
                }
            }
        }
    }
    for (game::HeroState& hero : g.heroes) {
        const std::optional<int32_t> max = MaxSpellPoints(hero, t);
        if (!max) return map::kNotReproduced;
        if (game::WearsArtifact(hero, kWizardsWell, t)) {
            if (*max > hero.spellPoints) hero.spellPoints = int16_t(*max);
        } else {
            const std::optional<int32_t> restored = SpellPointsRestored(hero, t, c.levelConstants);
            if (!restored) return map::kNotReproduced;
            int32_t v = hero.spellPoints + *restored;
            if (v > *max) v = *max;
            if (v > hero.spellPoints) hero.spellPoints = int16_t(v);
        }
    }
    for (const game::TownState& town : g.towns) {
        if (!Has(town.builtIncluded, kMageGuild1)) continue;
        for (int32_t id : {town.visitingHero, town.garrisonHero}) {
            if (id == -1) continue;
            if (id < 0 || size_t(id) >= g.heroes.size()) return map::kNotReproduced;
            game::HeroState& hero = g.heroes[size_t(id)];
            const std::optional<int32_t> max = MaxSpellPoints(hero, t);
            if (!max) return map::kNotReproduced;
            if (*max > hero.spellPoints) hero.spellPoints = int16_t(*max);
        }
    }
    g.flag90 = 0;
    return 0;
}

}  // namespace h3::adv

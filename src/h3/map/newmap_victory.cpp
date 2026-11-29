#include "h3/map/newmap_victory.h"

#include "h3/map/map_ids.h"

namespace h3::map {

namespace {

constexpr uint8_t kNone = 0xFF;
constexpr int32_t kMonster = content::Raw(content::ObjectType::Monster);
constexpr size_t kTeams = 0x0D;  // mapInfo+0x0D: the team of each player (signed bytes)

int32_t Team(const MapHeader& h, int32_t player) { return int8_t(h.U8(kTeams + size_t(player))); }

// The inlined loop "is team t human": a player p of 0..7 with team t (MOVSX compare) and is_human2. The original
// clamps p to 0..7 (game::isHuman), a no-op here.
bool TeamHuman(const MapHeader& h, int32_t team, const VictoryLossContext& ctx) {
    for (int32_t p = 0; p < game::kPlayerCount; ++p)
        if (Team(h, p) == team && ctx.human[size_t(p)]) return true;
    return false;
}

// The team of an owner byte: the owner's team for owners 0..127 (mapInfo+0x0D+owner — past the 8 entries it reads
// further header bytes), the owner itself when negative.
int32_t OwnerTeam(const MapHeader& h, int8_t owner) { return owner >= 0 ? Team(h, owner) : owner; }

int HumanTeams(const MapHeader& h, const VictoryLossContext& ctx) {
    int n = 0;
    for (int32_t t = 0; t < game::kPlayerCount; ++t) n += TeamHuman(h, t, ctx);  // teams 0..7
    return n;
}

// The hero search of "defeat hero" and "lose hero": the first hero whose x and y (10 bits) and z (4 bits) equal those
// of the condition's i32 coordinates at off (x, y, z). −1: none.
int32_t HeroAt(const MapHeader& h, size_t off, const std::vector<game::HeroState>& heroes) {
    const uint32_t x = uint32_t(h.I32(off)), y = uint32_t(h.I32(off + 4)), z = h.U8(off + 8);
    for (size_t i = 0; i < heroes.size(); ++i) {
        const game::HeroState& e = heroes[i];
        if (((uint32_t(uint16_t(e.x)) ^ x) & kPointCoordMask) == 0 &&
            ((uint32_t(uint16_t(e.y)) ^ y) & kPointCoordMask) == 0 && ((uint8_t(e.z) ^ z) & kPointZMask) == 0)
            return int32_t(i);
    }
    return -1;
}

// The town search of "capture town" and "lose town": the first town whose x, y, z bytes equal the condition's i32
// coordinates at off. nullptr: none.
const VictoryTown* TownAt(const MapHeader& h, size_t off, const std::vector<VictoryTown>* towns) {
    if (!towns) return nullptr;
    for (const VictoryTown& t : *towns)
        if (int32_t(t.x) == h.I32(off) && int32_t(t.y) == h.I32(off + 4) && int32_t(t.z) == h.I32(off + 8)) return &t;
    return nullptr;
}

}  // namespace

int ValidateVictoryLossConditions(MapHeader& h, bool full, const VictoryLossContext& ctx) {
    HeaderReadContext rc;
    rc.isDead = ctx.isDead;
    rc.campaign = ctx.campaign;
    rc.bigCampaignIndex = ctx.bigCampaignIndex;
    rc.campaignMapIndex = ctx.campaignMapIndex;
    ValidateVictoryOnRead(h, rc);
    if (!full) return 0;
    const bool heroesOk = ctx.heroes && ctx.heroes->size() == size_t(game::kHeroCount);
    static const std::vector<game::HeroState> kNoHeroes;
    const std::vector<game::HeroState>& heroes = heroesOk ? *ctx.heroes : kNoHeroes;

    if (h.VictoryType() == kVictoryDefeatHero) {  // +0x58 x, +0x5C y, +0x60 z -> +0x64 the hero
        if (!heroesOk) return kNotReproduced;
        h.SetI32(0x64, -1);
        const int32_t i = HeroAt(h, 0x58, heroes);
        if (i >= 0) {
            const int32_t owner = heroes[size_t(i)].owner;
            if (owner >= 0 && TeamHuman(h, owner, ctx)) h.SetU8(0x30, kNone);  // the owner taken as a team number
            else h.SetI32(0x64, i);
        }
        if (h.I32(0x64) == -1) h.SetU8(0x30, kNone);
    }
    if (h.VictoryType() == kVictoryDefeatMonster) {  // +0x68 x, +0x6C y, +0x70 z -> +0x38 its creature
        const MapBody* m = ctx.body;
        const int64_t index =
            m ? (int64_t(h.I32(0x70)) * m->size + h.I32(0x6C)) * m->size + h.I32(0x68) : -1;
        if (!m || index < 0 || index >= int64_t(m->cells.size())) return kNotReproduced;
        const MapCell& c = m->cells[size_t(index)];
        if (c.objectType == kMonster && (c.flags & kCellEntrance)) {
            h.SetI32(0x38, c.objectSubtype);
        } else {
            h.SetU8(0x30, kNone);
            h.SetI32(0x38, -1);
            h.SetU8(0x31, 1);
        }
    }
    if (h.VictoryType() == kVictoryCaptureTown) {  // +0x48 x, +0x4C y, +0x50 z
        const VictoryTown* t = TownAt(h, 0x48, ctx.towns);
        if (!t) return kNotReproduced;
        const int32_t team = OwnerTeam(h, t->owner);
        if (team >= 0 && TeamHuman(h, team, ctx)) h.SetU8(0x30, kNone);
    }
    if (h.LossType() == 1) {  // lose hero: +0x8C x, +0x90 y, +0x94 z -> +0x98 the hero
        if (!heroesOk) return kNotReproduced;
        h.SetI32(0x98, -1);
        const int32_t i = HeroAt(h, 0x8C, heroes);
        if (i >= 0) {
            const int32_t team = OwnerTeam(h, heroes[size_t(i)].owner);
            if (HumanTeams(h, ctx) > 1 || (team >= 0 && !TeamHuman(h, team, ctx))) h.SetU8(0x7C, kNone);
            else h.SetI32(0x98, i);
        }
        if (h.I32(0x98) == -1) h.SetU8(0x7C, kNone);
    }
    if (h.LossType() != 0) return 0;
    // lose town: +0x80 x, +0x84 y, +0x88 z
    const VictoryTown* t = TownAt(h, 0x80, ctx.towns);
    if (HumanTeams(h, ctx) > 1) {
        h.SetU8(0x7C, kNone);
        return 0;
    }
    if (!t) return kNotReproduced;
    const int32_t team = OwnerTeam(h, t->owner);
    if ((team >= 0 && !TeamHuman(h, team, ctx)) || uint8_t(t->owner) == kNone) h.SetU8(0x7C, kNone);
    return 0;
}

}  // namespace h3::map

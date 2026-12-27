#include "h3/mod/sodsp_movement.h"

#include "h3/mod/options.h"

namespace h3::mod {

namespace {

constexpr uint32_t kBoatFlag = 0x40000;
constexpr int32_t kNecklaceOfOceanGuidance = 0x47, kSeaCaptainsHat = 0x7b, kAdmiralsHat = 0x88;

// hero::getMobility(sea) whatever the hero's boat flag.
std::optional<int32_t> Mobility(const game::HeroState& h, bool sea, const game::HeroTables& t,
                                const game::HeroWorld& w) {
    if (bool(h.flags & kBoatFlag) == sea) return game::CalcMaxMovement(h, t, w);
    game::HeroState copy = h;
    copy.flags = sea ? (h.flags | kBoatFlag) : (h.flags & ~kBoatFlag);
    return game::CalcMaxMovement(copy, t, w);
}

// The sea record from getMobility(sea): on land without the Admiral's Hat SoD_SP adds the Sea Captain's Hat's bonus
// (movement.txt, [0x698b5c]) and with the Necklace of Ocean Guidance also the necklace's ([0x698b54]).
void SetSeaRecord(game::HeroState& h, int32_t sea, const game::HeroTables& t) {
    SeaRecord(h) = sea;
    if ((h.flags & kBoatFlag) || h.bodyArtifacts[0].id == kAdmiralsHat) return;
    const uint32_t necklace = uint32_t(t.movement->bonus[2]), hat = uint32_t(t.movement->bonus[5]);
    const uint32_t withHat = h.bodyArtifacts[0].id == kSeaCaptainsHat ? hat + necklace : necklace;
    uint32_t bonus = withHat - necklace;
    if (h.bodyArtifacts[2].id == kNecklaceOfOceanGuidance) bonus = withHat;
    if (bonus != 0) SeaRecord(h) = int32_t(uint32_t(sea) + bonus);
}

}  // namespace

bool RecordAfterInitialize(game::HeroState& h, int32_t current, const game::HeroTables& t, const game::HeroWorld& w) {
    if (!SodSpLoaded()) return true;
    const std::optional<int32_t> sea = Mobility(h, true, t, w);
    if (!sea) return false;
    LandRecord(h) = current;
    SetSeaRecord(h, *sea, t);
    return true;
}

bool RecordAfterRefill(game::HeroState& h, int32_t current, const game::HeroTables& t, const game::HeroWorld& w) {
    if (!SodSpLoaded()) return true;
    int32_t sea = current;
    if (!(h.flags & kBoatFlag)) {
        const std::optional<int32_t> m = Mobility(h, true, t, w);
        if (!m) return false;
        sea = *m;
        LandRecord(h) = current;
    } else {
        const std::optional<int32_t> land = Mobility(h, false, t, w);
        if (!land) return false;
        LandRecord(h) = *land;
    }
    SetSeaRecord(h, sea, t);
    return true;
}

bool RecordUnownedHeroes(std::vector<game::HeroState>& heroes, const game::HeroTables& t, const game::HeroWorld& w) {
    if (!SodSpLoaded()) return true;
    const bool movementBugs = SodSp(&Options::SodSp::movementBugs);
    for (size_t i = 0; i < heroes.size() && i < size_t(game::kHeroCount); ++i) {
        game::HeroState& h = heroes[i];
        if (h.owner != -1) continue;
        const std::optional<int32_t> land = Mobility(h, false, t, w);
        if (!land) return false;
        LandRecord(h) = *land;
        if (movementBugs) {
            if (h.movement != *land || h.maxMovement != *land) NoteChange("MovementBugs: unowned heroes");
            h.movement = h.maxMovement = *land;
        }
        const std::optional<int32_t> sea = Mobility(h, true, t, w);
        if (!sea) return false;
        SetSeaRecord(h, *sea, t);
    }
    return true;
}

std::optional<bool> RecordStables(game::HeroState& h, int32_t stablesBonus, const game::HeroTables& t,
                                  const game::HeroWorld& w) {
    if (!SodSpLoaded()) return true;
    int32_t base = LandRecord(h);
    if (base < 1) {
        const std::optional<int32_t> land = Mobility(h, false, t, w);
        if (!land) return std::nullopt;
        base = *land;
    }
    LandRecord(h) = int32_t(uint32_t(base) + uint32_t(stablesBonus));
    if (!(h.flags & kBoatFlag)) return true;
    NoteChange("SoD_SP loaded: stables in a boat");
    return false;
}

void AdmiralShare(game::HeroState& h, bool boarding, int32_t& multiplier, int32_t& divisor) {
    if (!SodSp(&Options::SodSp::admiralBugFix)) return;
    const int32_t before[2] = {multiplier, divisor};
    int32_t& landSide = boarding ? divisor : multiplier;  // the land maximum of the share
    int32_t& seaSide = boarding ? multiplier : divisor;
    if (LandRecord(h) < 1)
        LandRecord(h) = landSide;
    else
        landSide = LandRecord(h);
    if (SeaRecord(h) < 1)
        SeaRecord(h) = boarding ? h.maxMovement : seaSide;
    else
        seaSide = SeaRecord(h);
    if (multiplier != before[0] || divisor != before[1]) NoteChange("AdmiralBugFix");
}

bool RefreshMaxMovement(game::HeroState& h, int sea, const game::HeroTables& t, const game::HeroWorld& w) {
    if (!SodSpLoaded()) return true;
    const std::optional<int32_t> m = sea < 0 ? game::CalcMaxMovement(h, t, w) : Mobility(h, sea != 0, t, w);
    if (!m) return false;
    if (*m != h.maxMovement) NoteChange("SoD_SP loaded: maximum movement refreshed");
    h.maxMovement = *m;
    return true;
}

bool RefreshBoatHeroesMax(std::vector<game::HeroState>& heroes, const int32_t* ids, size_t count,
                          const game::HeroTables& t, const game::HeroWorld& w) {
    if (!SodSpLoaded()) return true;
    for (size_t i = 0; i < count; ++i) {
        if (ids[i] == -1) continue;  // H3Main::GetHero 0x4317d0: NULL
        if (ids[i] < 0 || size_t(ids[i]) >= heroes.size()) return false;
        game::HeroState& h = heroes[size_t(ids[i])];
        if ((h.flags & kBoatFlag) && !RefreshMaxMovement(h, 1, t, w)) return false;
    }
    return true;
}

bool DeallocateInBoat(game::HeroState& h) {
    if (!SodSp(&Options::SodSp::movementBugs)) return true;
    if (SeaRecord(h) == 0) return false;
    const int32_t movement = int32_t(int64_t(int32_t(uint32_t(LandRecord(h)) * uint32_t(h.movement))) / SeaRecord(h));
    if (movement != h.movement) NoteChange("MovementBugs: deallocate in a boat");
    h.movement = movement;
    return true;
}

}  // namespace h3::mod

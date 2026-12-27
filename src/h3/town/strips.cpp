#include "h3/town/strips.h"

#include "h3/game/game_ids.h"
#include "h3/game/hero_skills.h"
#include "h3/game/player_did.h"

namespace h3::town {

namespace {

using map::kNotReproduced;

// townManager::setArmyCommand's commands (townManager::doCommand's numbers).
constexpr int32_t kCommandRestricted = -1, kCommandCreatureWindow = 1, kCommandMerge = 2, kCommandMove = 3,
                  kCommandSplit = 5;
constexpr int32_t kMaxHeroesPerPlayer = 8;  // the heroes a player may own on the map

}  // namespace

int32_t StripCommand(const StripClick& c, bool splitEnabled, int32_t localPlayer) {
    bool restricted = false;
    if (NumArmies(c.src) == 1) {
        if (c.inTown) {
            if ((c.srcIsHeroStrip || c.townGarrisonHero) && !c.sameStrip) restricted = true;
        } else if (c.srcIsHeroStrip && !c.sameStrip) {
            restricted = true;
        }
    }
    if (c.sameStrip && c.srcIndex == c.destIndex) return kCommandCreatureWindow;
    if (c.srcOwner != localPlayer) return kSelectArmy;
    const int32_t anchor = c.dest.types[c.destIndex], selected = c.src.types[c.srcIndex];
    if (anchor == selected && c.srcOwner == c.destOwner) {
        if (splitEnabled) return kCommandSplit;
        return restricted ? kCommandRestricted : kCommandMerge;
    }
    if (splitEnabled) {
        if (anchor == -1) return kCommandSplit;
    } else if (anchor == -1) {
        return restricted ? kCommandRestricted : kCommandMove;
    }
    if (c.destOwner != c.srcOwner) return kSelectArmy;
    return kCommandMove;
}

void MergeStacks(ArmyRef src, int32_t srcIndex, ArmyRef dest, int32_t& destIndex, bool sameStrip) {
    if (!sameStrip) {
        const int32_t creature = src.types[srcIndex];
        if (dest.types[destIndex] != creature) {
            for (int i = 0; i < game::kArmySlotCount; ++i)
                if (dest.types[i] == creature) {
                    destIndex = i;
                    break;
                }
        }
    }
    dest.counts[destIndex] += src.counts[srcIndex];
    src.types[srcIndex] = -1;
    src.counts[srcIndex] = 0;
}

void SwapStacks(ArmyRef src, int32_t srcIndex, ArmyRef dest, int32_t destIndex) {
    game::ArmyGroupSwap(src.types, src.counts, srcIndex, dest.types, dest.counts, destIndex);
}

SplitLimits SplitArmyLimits(ArmyRef src, int32_t srcIndex, ArmyRef dest, int32_t destIndex, bool srcRestricted,
                            bool destRestricted) {
    SplitLimits l;
    l.source = src.counts[srcIndex];
    l.destination = dest.counts[destIndex];
    l.total = l.destination + l.source;
    const bool destOnly = destRestricted && NumArmies(dest) == 1;
    l.sourceMustKeep = int8_t((srcRestricted && NumArmies(src) == 1) || destOnly);
    l.minimumTransfer = int8_t(destOnly);
    return l;
}

void SplitArmyAccept(ArmyRef src, int32_t srcIndex, ArmyRef dest, int32_t destIndex, const SplitLimits& l,
                     int32_t destinationTroops) {
    const int32_t minimum = l.minimumTransfer, maximum = l.total - l.sourceMustKeep;
    int32_t moved = destinationTroops;
    if (moved < minimum) moved = minimum;
    else if (maximum < moved) moved = maximum;
    dest.types[destIndex] = src.types[srcIndex];
    dest.counts[destIndex] = moved;
    if (!dest.counts[destIndex]) dest.types[destIndex] = -1;
    src.counts[srcIndex] = l.total - moved;
    if (!src.counts[srcIndex]) src.types[srcIndex] = -1;
}

int MoveHeroToGarrison(map::NewMapGame& g, int32_t town, bool localHuman, const adv::OwnershipContext& c,
                       bool& refused) {
    // not ported: townManager::newStrips GOG 0x5c6e10 — the town screen's army strips (UI only).
    // ui only: normalDialog GOG 0x4f6570 - the refusal's message is the caller's (`refused`: the town screen's
    // TownManager::DoCommand and HumanTurn's town commands show genrltxt's no-room line).
    refused = false;
    if (!localHuman) return 0;
    // Inlined here: playerData::isLocalHuman GOG 0x4bad80 (g_currentPlayer's: the caller's localHuman)
    if (town < 0 || size_t(town) >= g.towns.size()) return kNotReproduced;
    const game::Doing doing(game::Did::kGarrison, -1, town);
    uint8_t result = 0;
    if (adv::AddGarrisonHero(g, g.towns[size_t(town)].owner, town, c, result) != 0) return kNotReproduced;
    refused = result == 0;
    return 0;
}

int MoveHeroFromGarrison(map::NewMapGame& g, int32_t town, bool localHuman, const adv::OwnershipContext& c,
                         bool& refused) {
    // not ported: townManager::newStrips GOG 0x5c6e10 — the town screen's army strips (UI only).
    // ui only: normalDialog GOG 0x4f6570 - the refusals' messages are the caller's (`refused`: the hero limit's or the
    // empty garrison's line, shown by the town screen's TownManager::DoCommand and HumanTurn's town commands).
    refused = false;
    if (!localHuman) return 0;
    // Inlined here: playerData::isLocalHuman GOG 0x4bad80 (g_currentPlayer's: the caller's localHuman flag)
    if (town < 0 || size_t(town) >= g.towns.size()) return kNotReproduced;
    game::TownState& t = g.towns[size_t(town)];
    if (t.owner < 0 || t.owner >= map::kPlayerCount) return kNotReproduced;
    if (g.players[size_t(t.owner)].heroCount >= kMaxHeroesPerPlayer) {
        // Inlined here: formatString GOG 0x50c600 (the hero-limit text: the caller's, TownManager::DoCommand)
        refused = true;
        return 0;
    }
    const std::optional<ArmyRef> army = TownArmy(g, t);
    if (!army) return kNotReproduced;
    if (NumArmies(*army) == 0) {
        // Inlined here: armyGroup::getNumArmies GOG 0x44acc0 (NumArmies)
        refused = true;
        return 0;
    }
    const game::Doing doing(game::Did::kGarrison, -1, town);
    return adv::RemoveGarrisonHero(g, town, c);
}

int SwapTownHeroes(map::NewMapGame& g, int32_t town, bool localHuman, int32_t currentPlayer,
                   const adv::OwnershipContext& c) {
    if (!localHuman) return 0;
    const game::Doing doing(game::Did::kGarrison, -1, town);
    return adv::SwapHeroes(g, town, currentPlayer, c);
}

}  // namespace h3::town

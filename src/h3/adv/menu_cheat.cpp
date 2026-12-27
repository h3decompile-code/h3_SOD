// handleAppSpecificMenuCommands GOG 0x4f4350 (h3/adv/menu_cheat.h).
#include "h3/adv/menu_cheat.h"

#include <cstring>

#include "h3/game/hero_level.h"
#include "h3/game/hero_skills.h"
#include "h3/mod/sodsp_state.h"

namespace h3::adv {

namespace {

constexpr int32_t kRevealCoordinate = 30, kRevealRadius = 180;
constexpr int32_t kMovementBonus = 299999;
constexpr int32_t kResourceBonus = 100, kGoldBonus = 100000, kGold = 6, kResourceCount = 7;
constexpr int32_t kArmyQuantity = 5, kSecondaryLevels = 4;
constexpr int kSpellCount = 70;
constexpr int16_t kSpellPoints = 999;
constexpr int32_t kSpellbook = 0;
constexpr uint32_t kChecked = 8, kUnchecked = 0;  // MF_CHECKED, MF_UNCHECKED

int Refuse(const char** refused, const char* what) {
    if (refused) *refused = what;
    return map::kNotReproduced;
}

}  // namespace

// handleAppSpecificMenuCommands GOG 0x4f4350 (idItem in ECX).
// Inlined here: markGameAsCheated (game+0x1f69c, the campaign's game+0x1f458 when g_inCampaign), game::getCurrHero,
// game::getNumMapLevels (the header's underground byte + 1, as the asm reads it), hero::addSpell GOG 0x4d9330
// (game::AddSpell). The jump tables: 0x9c7b..0x9cd0 at GOG 0x4f4abc (the ids no arm takes there fall to the ranges),
// 0xb799..0xb79e at 0x4f4b14, the spell arms' 0..9 at 0x4f4b38.
int HandleAppSpecificMenuCommands(int32_t id, MenuCheatWorld& w, int32_t* result, const char** refused) {
    if (id != kMenuExit && mod::SodSpFeature(mod::kFeatureNoCheatMenus)) {  // SoD_SP's HiHook 0x4f49e0
        *result = 1;
        return 0;
    }
    map::NewMapGame& g = *w.game;
    *result = 0;
    const bool playerSet = w.currentPlayer >= 0;
    if (playerSet && w.currentPlayer >= map::kPlayerCount)
        return Refuse(refused, "handleAppSpecificMenuCommands: g_currentPlayer past the players");
    game::HeroState* hero = nullptr;  // g_currentPlayer && getCurrHeroId() != -1 ? getCurrHero() : 0
    if (playerSet) {
        const int32_t current = g.players[size_t(w.currentPlayer)].currentHero;
        if (current != -1) {
            if (current < 0 || size_t(current) >= g.heroes.size())
                return Refuse(refused, "handleAppSpecificMenuCommands: the current hero past the heroes");
            hero = &g.heroes[size_t(current)];
        }
    }
    const auto mark = [&w] {  // markGameAsCheated
        if (w.cheater) *w.cheater = 1;
        if (w.campaignCheater) *w.campaignCheater = 1;
    };
    const auto check = [&w](uint32_t item, uint8_t on) {
        if (w.checkMenuItem) w.checkMenuItem(item, on ? kChecked : kUnchecked);
    };
    const auto toggleCombat = [&](size_t flag, uint32_t item) {
        mark();
        if (!w.combatDebugFlags) return false;
        uint8_t& f = w.combatDebugFlags[flag];
        f = f == 0;
        check(item, f);
        return true;
    };
    const auto drawFrame = [&w] {
        if (w.drawFrame) w.drawFrame();
    };
    switch (id) {
    case kMenuExit:
        if (w.postClose) w.postClose();
        return 0;
    case kMenuForceVictory:
        mark();
        if (!w.checkEndGame || w.checkEndGame(1) != 0) return Refuse(refused, "handleAppSpecificMenuCommands: checkEndGame");
        return 0;
    case kMenuForceDefeat:
        if (!w.checkEndGame || w.checkEndGame(2) != 0) return Refuse(refused, "handleAppSpecificMenuCommands: checkEndGame");
        return 0;
    case kMenuToggleViewAll:
        mark();
        if (!w.viewAll) return Refuse(refused, "handleAppSpecificMenuCommands: the adventure manager");
        *w.viewAll = *w.viewAll == 0;
        check(kMenuToggleViewAll, *w.viewAll);
        return 0;
    case kMenuReveal: {
        mark();
        if (!w.towns) return Refuse(refused, "handleAppSpecificMenuCommands: the town world");
        for (int32_t level = 0; level < int32_t(g.map.header.U8(0x1C)) + 1; ++level)
            if (!map::SetVisibility(kRevealCoordinate, kRevealCoordinate, level, w.localPlayer, kRevealRadius, true,
                                    *w.towns))  // game::setVisibility GOG 0x49d160
                return Refuse(refused, "handleAppSpecificMenuCommands: setVisibility");
        if (hero && w.reseed) w.reseed();
        if (w.updateRadar) w.updateRadar();
        if (w.completeDraw) w.completeDraw();
        if (w.updateScreen) w.updateScreen();
        return 0;
    }
    case kMenuMovement:
        mark();
        if (hero) hero->movement = kMovementBonus;
        return 0;
    case kMenuResources: {
        mark();
        if (!playerSet) return Refuse(refused, "handleAppSpecificMenuCommands: g_currentPlayer is NULL");
        map::PlayerState& player = g.players[size_t(w.currentPlayer)];
        for (int32_t r = 0; r < kResourceCount; ++r)
            player.resources[size_t(r)] =
                int32_t(uint32_t(player.resources[size_t(r)]) + uint32_t(r == kGold ? kGoldBonus : kResourceBonus));
        if (w.updateResourceDisplay) w.updateResourceDisplay();
        return 0;
    }
    case kMenuCombatNoSpellLimit:
        if (!toggleCombat(0, kMenuCombatNoSpellLimit)) return Refuse(refused, "handleAppSpecificMenuCommands: the combat manager");
        return 0;
    case kMenuCombatKillOpposing:
    case kMenuCombatKillActing: {
        const int32_t side = id == kMenuCombatKillOpposing ? 1 - w.combatSide : w.combatSide;
        bool cheated = false;
        if (!w.cheatKillSide || w.cheatKillSide(side, cheated) != 0)
            return Refuse(refused, "handleAppSpecificMenuCommands: cheatKillSide");
        if (cheated) mark();
        return 0;
    }
    case kMenuCombatShowHidden:
        if (!toggleCombat(1, kMenuCombatShowHidden)) return Refuse(refused, "handleAppSpecificMenuCommands: the combat manager");
        drawFrame();
        return 0;
    case kMenuCombatShowBlocked:
        if (!toggleCombat(2, kMenuCombatShowBlocked) || !w.combatBackgroundDrawn)
            return Refuse(refused, "handleAppSpecificMenuCommands: the combat manager");
        *w.combatBackgroundDrawn = 0;
        drawFrame();
        return 0;
    case kMenuCombatRebuildObstacles:
        mark();
        if (!w.placeAllObstacles || w.placeAllObstacles() != 0)
            return Refuse(refused, "handleAppSpecificMenuCommands: placeAllObstacles");
        drawFrame();
        return 0;
    case kMenuCombatNothing:
        return 0;
    default:
        break;
    }
    // The ranges (and every other id: 1).
    const auto combatHero = [&w, &hero]() -> bool {
        if (!w.combatActive) return true;
        if (w.combatSide < 0 || w.combatSide > 1) return false;
        hero = w.combatHeroes[size_t(w.combatSide)];
        return true;
    };
    if (id >= kMenuArmyFirst && id < kMenuArmyLast) {
        mark();
        if (!playerSet) return Refuse(refused, "handleAppSpecificMenuCommands: g_currentPlayer is NULL");
        if (hero) {  // getCurrHeroId() != -1: giveArmy(&getHeroReference(id).m_army, type, 5, -1) GOG 0x4ca340
            uint8_t army[0x38];
            std::memcpy(army, hero->armyTypes, 0x1c);
            std::memcpy(army + 0x1c, hero->armyCounts, 0x1c);
            if (!game::GiveArmy(army, sizeof army, id - kMenuArmyFirst, kArmyQuantity, -1))
                return Refuse(refused, "handleAppSpecificMenuCommands: giveArmy");
            std::memcpy(hero->armyTypes, army, 0x1c);
            std::memcpy(hero->armyCounts, army + 0x1c, 0x1c);
            if (w.updateBottomView) w.updateBottomView();
        }
        return 0;
    }
    *result = 1;
    if (id >= kMenuSecondaryFirst && id < kMenuSecondaryLast) {
        mark();
        if (!combatHero()) return Refuse(refused, "handleAppSpecificMenuCommands: the combat side past the heroes");
        if (hero)  // hero::setSS GOG 0x4e2210
            game::SetSecondarySkill(*hero, (id - kMenuSecondaryFirst) / kSecondaryLevels,
                                    (id - kMenuSecondaryFirst) % kSecondaryLevels);
        return 0;
    }
    if (id >= kMenuArtifactFirst && id < kMenuArtifactLast) {
        mark();
        if (hero) {  // hero::giveArtifact(art, 0, 0) GOG 0x4e3070
            if (!w.artifacts) return Refuse(refused, "handleAppSpecificMenuCommands: the artifact context");
            game::HeroArtifact a;
            a.id = id - kMenuArtifactFirst;
            a.extra = -1;
            if (map::GiveArtifactToHero(*hero, a, false, false, *w.artifacts) != 0)
                return Refuse(refused, "handleAppSpecificMenuCommands: giveArtifact");
        }
        return 0;
    }
    if (id >= kMenuSpellAll && id < kMenuSpellLast) {
        if (!combatHero()) return Refuse(refused, "handleAppSpecificMenuCommands: the combat side past the heroes");
        if (!hero) return 0;
        mark();
        if (!w.tables || !w.tables->spells || w.tables->spells->size() < size_t(kSpellCount))
            return Refuse(refused, "handleAppSpecificMenuCommands: the tables");
        if (!game::WearsArtifact(*hero, kSpellbook, *w.tables)) {  // hero::isWieldingArtifact GOG 0x4d91f0
            if (!w.artifacts) return Refuse(refused, "handleAppSpecificMenuCommands: the artifact context");
            game::HeroArtifact book;
            book.id = kSpellbook;
            book.extra = -1;
            if (map::GiveArtifactToHero(*hero, book, true, true, *w.artifacts) != 0)  // giveArtifact(book, 1, 1)
                return Refuse(refused, "handleAppSpecificMenuCommands: giveArtifact");
        }
        const int32_t arm = id - kMenuSpellAll;
        if (arm == 0) {
            for (int spell = 0; spell < kSpellCount; ++spell) game::AddSpell(*hero, spell);
        } else if (arm >= 1 && arm <= 4) {
            const uint32_t bit = 1u << (arm - 1);
            for (int spell = 0; spell < kSpellCount; ++spell)
                if ((*w.tables->spells)[size_t(spell)].school & bit) game::AddSpell(*hero, spell);
        } else if (arm >= 5 && arm <= 9) {
            for (int spell = 0; spell < kSpellCount; ++spell)
                if ((*w.tables->spells)[size_t(spell)].level == arm - 4) game::AddSpell(*hero, spell);
        }
        hero->spellPoints = kSpellPoints;
        return 0;
    }
    return 0;
}

}  // namespace h3::adv

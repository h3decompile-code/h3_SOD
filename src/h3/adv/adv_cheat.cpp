// checkAdvCheatCode GOG 0x402450 (h3/adv/adv_cheat.h).
#include "h3/adv/adv_cheat.h"

#include <cstdio>
#include <cstring>

#include "h3/adv/adv_ids.h"
#include "h3/adv/ai_value.h"
#include "h3/adv/new_day.h"
#include "h3/combat/attack.h"
#include "h3/game/hero_skills.h"
#include "h3/mod/options.h"
#include "h3/mod/sodsp_state.h"

namespace h3::adv {

namespace {

constexpr int32_t kArchangel = content::Raw(content::CreatureId::Archangel);
constexpr int32_t kBlackKnight = content::Raw(content::CreatureId::BlackKnight);
constexpr int32_t kSpellbook = content::Raw(content::ArtifactId::Spellbook), kBallista = content::Raw(content::ArtifactId::Ballista),
                  kAmmoCart = content::Raw(content::ArtifactId::AmmoCart),
                  kFirstAidTent = content::Raw(content::ArtifactId::FirstAidTent);  // artifacts
constexpr size_t kGoldIndex = content::Raw(content::Resource::Gold);
constexpr size_t kSpellbookSlot = 17;
constexpr int kSpellCount = 70;
constexpr uint32_t kLuckCheat = 0x00400000, kMoraleCheat = 0x00800000, kSpeedCheat = 0x01000000;
constexpr size_t kTextExperienceLimit = 2, kTextCheater = 261;

int Refuse(const char** refused, const char* what) {
    if (refused) *refused = what;
    return map::kNotReproduced;
}

}  // namespace

// checkAdvCheatCode GOG 0x402450 (std::string& chatString).
static int AdvCheatCode(std::string& line, AdvCheatWorld& w, const char** refused) {
    // Inlined here: TCheatCode::TCheatCode(const char*) (TCheatCode::encode GOG 0x402a30: combat::EncodeCheatCode),
    // TCheatCode::compare (_strcmpi), game::getCurrHero, game::getNumMapLevels, markGameAsCheated.
    // Inlined here: hero::addSpell GOG 0x4d9330 (game::AddSpell)
    // Inlined here: hero::getExperienceIncrement GOG 0x4da420 (of m_level: the ExperienceForLevel difference)
    if (mod::SodSpFeature(mod::kFeatureNoCombatCheats)) return 0;  // SoD_SP's HiHook 0x402450
    map::NewMapGame& g = *w.game;
    if (w.currentPlayer < 0 || w.currentPlayer >= map::kPlayerCount)
        return Refuse(refused, "checkAdvCheatCode: g_currentPlayer is NULL");
    map::PlayerState& player = g.players[size_t(w.currentPlayer)];
    game::HeroState* hero = nullptr;  // g_game->getCurrHero()
    if (player.currentHero != -1) {
        if (player.currentHero < 0 || size_t(player.currentHero) >= g.heroes.size())
            return Refuse(refused, "checkAdvCheatCode: the current hero past the heroes");
        hero = &g.heroes[size_t(player.currentHero)];
    }
    const std::string code = combat::EncodeCheatCode(line.c_str());
    const auto is = [&code](const char* encoded) { return _stricmp(code.c_str(), encoded) == 0; };
    const int levels = g.map.header.HasUnderground() ? 2 : 1;  // game::getNumMapLevels
    const auto bottom = [&w] {
        if (w.updateBottomView) w.updateBottomView();
    };
    const auto redraw = [&w] {
        if (w.redrawAdvScreen) w.redrawAdvScreen();
    };
    const auto reseed = [&w, hero] {
        if (hero && w.reseed) w.reseed();
    };
    // hero::giveArtifact GOG 0x4e3070 (art, notify, checkWin) for an artifact the hero lacks.
    const auto give = [&w, &hero](int32_t id, bool notifyAndCheck) {
        game::HeroArtifact a;
        a.id = id;
        a.extra = -1;
        return map::GiveArtifactToHero(*hero, a, notifyAndCheck, notifyAndCheck, *w.artifacts);
    };
    bool cheatUsed = false;
    if (is("ajpgevavgl") && hero) {  // nwctrinity
        cheatUsed = true;
        for (int slot = 0; slot < game::kArmySlotCount; ++slot)
            if (hero->armyTypes[slot] == -1)
                game::ArmyGroupAdd(hero->armyTypes, hero->armyCounts, kArchangel, 5, slot);  // armyGroup::add GOG 0x44ace0
        bottom();
    } else if (is("ajpntragf") && hero) {  // nwcagents
        cheatUsed = true;
        for (int slot = 0; slot < game::kArmySlotCount; ++slot)
            if (hero->armyTypes[slot] == -1) game::ArmyGroupAdd(hero->armyTypes, hero->armyCounts, kBlackKnight, 10, slot);
        bottom();
    } else if (is("ajpybgfbsthaf") && hero) {  // nwclotsofguns
        cheatUsed = true;
        if (!w.artifacts) return Refuse(refused, "checkAdvCheatCode: the artifact context");
        for (int32_t id : {kAmmoCart, kBallista, kFirstAidTent})
            if (!HasArtifact(*hero, id) && give(id, false) != 0)  // hero::hasArtifact GOG 0x4d91b0
                return Refuse(refused, "checkAdvCheatCode: giveArtifact");
    } else if (is("ajparb") && hero) {  // nwcneo
        cheatUsed = true;
        if (!w.level || !w.levelConstants) return Refuse(refused, "checkAdvCheatCode: the level world");
        const std::optional<int32_t> next = game::ExperienceForLevel(hero->level + 1, *w.levelConstants);
        const std::optional<int32_t> now = game::ExperienceForLevel(hero->level, *w.levelConstants);
        if (!next || !now) return Refuse(refused, "checkAdvCheatCode: getExperience");
        const int32_t increment = int32_t(uint32_t(*next) - uint32_t(*now));
        // hero::giveExperience GOG 0x4e33b0 (increment, 1, 1): the limit's window after the capped experience.
        bool capped = false;
        const uint8_t maxLevel = w.level->maxHeroLevel;  // as game::GiveExperience reads it
        if (maxLevel > 0) {
            const std::optional<int32_t> cap = game::ExperienceForLevel(maxLevel, *w.levelConstants);
            if (!cap) return Refuse(refused, "checkAdvCheatCode: the level limit");
            capped = int32_t(uint32_t(hero->experience) + uint32_t(increment)) > *cap;
        }
        mod::CheatExperienceScope sodspCheat;  // SoD_SP's HiHook 0x4025f5 marks this call (its experience guard)
        if (!game::GiveExperience(*hero, increment, true, *w.level)) return Refuse(refused, "checkAdvCheatCode: giveExperience");
        if (capped && hero->owner >= 0 && hero->owner < game::kPlayerCount && w.level->localHuman[size_t(hero->owner)]) {
            const std::string& f = w.general && kTextExperienceLimit < w.general->size() ? (*w.general)[kTextExperienceLimit]
                                                                                       : std::string();
            char buf[1024];
            std::snprintf(buf, sizeof buf, f.c_str(), game::HeroNameText(*hero).c_str());  // formatString
            if (!w.limitDialog) return Refuse(refused, "checkAdvCheatCode: the experience limit's window");
            w.limitDialog(buf);
        }
    } else if (is("ajpsbyybjgurjuvgrenoovg") && hero) {  // nwcfollowthewhiterabbit
        cheatUsed = true;
        hero->flags |= kLuckCheat;
        bottom();
    } else if (is("ajparohpunqarmmne") && hero) {  // nwcnebuchadnezzar
        cheatUsed = true;
        hero->flags |= kSpeedCheat;
        if (!w.tables || !w.heroWorld) return Refuse(refused, "checkAdvCheatCode: getMobility's world");
        const std::optional<int32_t> mobility = game::CalcMaxMovement(*hero, *w.tables, *w.heroWorld);  // GOG 0x4e4d90
        if (!mobility) return Refuse(refused, "checkAdvCheatCode: getMobility");
        hero->movement = *mobility;
        hero->maxMovement = *mobility;
    } else if (is("ajpzbecurhf") && hero) {  // nwcmorpheus
        cheatUsed = true;
        hero->flags |= kMoraleCheat;
        bottom();
    } else if (is("ajpbenpyr")) {  // nwcoracle
        cheatUsed = true;
        g.visits.players[size_t(w.currentPlayer)].extraPieces = 0x30;
        if (!w.viewPuzzle) return Refuse(refused, "checkAdvCheatCode: viewPuzzle");
        if (w.viewPuzzle() != 0) return Refuse(refused, "checkAdvCheatCode: viewPuzzle");
    } else if (is("ajpjungvfgurzngevk")) {  // nwcwhatisthematrix
        cheatUsed = true;
        if (!w.towns) return Refuse(refused, "checkAdvCheatCode: the town world");
        for (int z = 0; z < levels; ++z)
            if (!map::SetVisibility(0, 0, z, w.localPlayer, 200, false, *w.towns))  // game::setVisibility GOG 0x49d160
                return Refuse(refused, "checkAdvCheatCode: setVisibility");
        reseed();
        redraw();
    } else if (is("ajpvtabenaprvfoyvff")) {  // nwcignoranceisbliss
        cheatUsed = true;
        if (!w.towns || !w.tables || !w.levelConstants) return Refuse(refused, "checkAdvCheatCode: the town world");
        for (int z = 0; z < levels; ++z)
            if (!ResetVisibility(0, 0, z, -1, 200, *w.towns))  // game::resetVisibility GOG 0x49d3d0
                return Refuse(refused, "checkAdvCheatCode: resetVisibility");
        // game::resetAllPlayerVisibility GOG 0x4c7c50
        if (ResetAllPlayerVisibility(g, *w.towns, *w.tables, *w.levelConstants) != 0)
            return Refuse(refused, "checkAdvCheatCode: resetAllPlayerVisibility");
        reseed();
        redraw();
    } else if (is("ajpgurpbafgehpg")) {  // nwctheconstruct
        cheatUsed = true;
        for (size_t r = 0; r < player.resources.size(); ++r) player.resources[r] += r == kGoldIndex ? 100000 : 100;
        if (w.updateResourceDisplay) w.updateResourceDisplay();
    } else if (is("ajpoyhrcvyy")) {  // nwcbluepill
        cheatUsed = true;
        if (!w.checkEndGame || w.checkEndGame(2) != 0) return Refuse(refused, "checkAdvCheatCode: checkEndGame");
    } else if (is("ajperqcvyy")) {  // nwcredpill
        cheatUsed = true;
        if (!w.checkEndGame || w.checkEndGame(1) != 0) return Refuse(refused, "checkAdvCheatCode: checkEndGame");
    } else if (is("ajpgurervfabfcbba") && hero) {  // nwcthereisnospoon
        cheatUsed = true;
        hero->spellPoints = 999;
        if (hero->bodyArtifacts[kSpellbookSlot].id != kSpellbook) {  // Inlined here: hero::isWieldingArtifact GOG 0x4d91f0 (slot 17)
            if (!w.artifacts) return Refuse(refused, "checkAdvCheatCode: the artifact context");
            if (give(kSpellbook, true) != 0) return Refuse(refused, "checkAdvCheatCode: giveArtifact");
        }
        for (int spell = 0; spell < kSpellCount; ++spell) game::AddSpell(*hero, spell);
        bottom();
    } else if (is("ajpmvba")) {  // nwczion
        cheatUsed = true;
        if (!w.buildAllBuildings) return Refuse(refused, "checkAdvCheatCode: g_buildAllBuildings");
        *w.buildAllBuildings = *w.buildAllBuildings == 0;
    } else if (is("ajpcuvfurecevpr")) {  // nwcphisherprice: no cheat mark
        if (mod::Current().hd.loaded) return 0;  // _HD3_.dll jumps over this arm (ENG 0x402947)
        if (!w.saturated) return Refuse(refused, "checkAdvCheatCode: the saturated palette's flag");
        *w.saturated = *w.saturated == 0;
        if (w.graphics) w.graphics(*w.saturated != 0);
        redraw();
        return 0;
    }
    if (cheatUsed) {
        line = w.general && kTextCheater < w.general->size() ? (*w.general)[kTextCheater] : std::string();
        if (w.cheater) *w.cheater = 1;  // markGameAsCheated
        if (w.campaignCheater) *w.campaignCheater = 1;
    }
    return 0;
}

// HD+'s HiHook on it (0x402450, handler 0x0109a2c0): the word "nwctheone" runs the three cheats below through the
// original, one after another, and a current hero on land gets Fly at expert level for the day.
int CheckAdvCheatCode(std::string& line, AdvCheatWorld& w, const char** refused) {
    static constexpr const char kAllWord[] = "ajpgurbar";  // nwctheone
    static constexpr const char* kItsCheats[] = {"nwctrinity", "nwcnebuchadnezzar", "nwcwhatisthematrix"};
    constexpr int32_t kExpertFly = 3;
    if (!mod::HdMapRules() || mod::SodSpFeature(mod::kFeatureNoCombatCheats) ||
        _stricmp(combat::EncodeCheatCode(line.c_str()).c_str(), kAllWord) != 0)
        return AdvCheatCode(line, w, refused);
    mod::NoteChange("HD+: the cheat word of three cheats");
    for (const char* cheat : kItsCheats) {
        line = cheat;
        if (const int r = AdvCheatCode(line, w, refused); r != 0) return r;
    }
    const int32_t id = w.game->players[size_t(w.currentPlayer)].currentHero;
    if (id == -1) return 0;
    game::HeroState& hero = w.game->heroes[size_t(id)];
    if (!(hero.flags & hero_flag::kInBoat)) hero.flyPower = kExpertFly;
    return 0;
}

}  // namespace h3::adv

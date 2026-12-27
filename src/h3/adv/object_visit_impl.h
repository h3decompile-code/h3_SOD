#pragma once
// The internals of the object visits (h3/adv/object_visit.h): one visit's state and the handlers, defined across
// object_visit*.cpp.
#include <array>
#include <optional>
#include <string>

#include "h3/adv/adv_ids.h"
#include "h3/adv/object_visit.h"
#include "h3/adv/env_sounds.h"
#include "h3/mod/options.h"

namespace h3::adv::visit {

using game::HeroState;
using map::kNotReproduced;
namespace o = object;

constexpr int kGold = content::Raw(content::Resource::Gold), kGems = content::Raw(content::Resource::Gems),
              kWood = content::Raw(content::Resource::Wood);
constexpr int32_t kBottomViewMessage = -100;  // the recorded bvResMsg's "type"
constexpr int32_t kShipyardWindow = -101;     // the recorded doShipyard window's "type" (its answer: OK builds)
constexpr int32_t kRewardsWindow = -102;      // the recorded extendedDialog's "type" (object_visit_boxes.cpp)
constexpr int32_t kTownScreen = -103;         // the recorded town::view(0) of a human (its second argument: the town)
// dispatchEvent's screen calls as recorded (VisitWorld::ScreenCall; the arguments follow): mouseManager::setPointer
// (frame, set), showPointer(force), advManager::completeDraw(force), updateScreen(a, b), updateRadar(five arguments,
// then m_radarOrigin's x, y and z), GameTime::delayTil (the delay), advWindow::updateHeroLocators(a, b, c),
// advManager::updBottomView(a, b, c), advWindow::updateHeroLocator(a, b, c).
constexpr int32_t kScreenSetPointer = -130, kScreenShowPointer = -131, kScreenCompleteDraw = -132,
                  kScreenUpdateScreen = -133, kScreenUpdateRadar = -134, kScreenDelay = -135,
                  kScreenHeroLocators = -136, kScreenBottomView = -137, kScreenHeroLocator = -138;
constexpr int kDiplomacy = content::Raw(content::SecondarySkill::Diplomacy);
constexpr int kWisdom = content::Raw(content::SecondarySkill::Wisdom);
constexpr int kLeadership = content::Raw(content::SecondarySkill::Leadership);
constexpr int kSpellbook = content::Raw(content::ArtifactId::Spellbook);

// type_quest::getType (map::Quest::type): the quest classes (H3API H3Quest).
enum : int32_t {
    kQuestExperience = 1, kQuestPrimarySkills, kQuestDefeatHero, kQuestDefeatMonster, kQuestArtifacts, kQuestCreatures,
    kQuestResources, kQuestBeHero, kQuestBePlayer,
};
// TSeerReward's type (map::SeerHut::rewardType).
enum : int32_t {
    kRewardExperience = 1, kRewardSpellPoints, kRewardMorale, kRewardLuck, kRewardResource, kRewardPrimarySkill,
    kRewardSecondarySkill, kRewardArtifact, kRewardSpell, kRewardCreature,
};

// sprintf into a string (the visits format into g_text and formatString's buffers).
std::string FormatText(const char* format, ...);

// hero +0x57: visitedObjects[] (one bit per object of the kind, by the cell's data).
enum : int {
    kVisitLearningStone = 0, kVisitMarletto, kVisitGarden, kVisitMercenaryCamp, kVisitStarAxis, kVisitTree,
    kVisitLibrary, kVisitArena, kVisitSchoolOfMagic, kVisitSchoolOfWar,
};

// One visit: the world, the hero, the cell and the point.
struct Visit {
    VisitWorld& w;
    map::NewMapGame& g;
    HeroState& h;
    int32_t hero;
    map::MapCell* cell;
    uint32_t point;
    bool human;
    std::string gText;  // g_text [0x6973d8]: what this visit last formatted there (a dialog may show it again)
    bool finishHeroes = true;  // doCombat's finishHeroes (advManager::doNetCombat passes 0: the defender's machine)

    int Refuse(const char* what) {
        w.refused = what;
        return kNotReproduced;
    }
    // A visit's result: not reproduced when a helper that cannot return a refusal noted one (w.refused) on the way.
    int Finish(int result) const { return w.refused ? kNotReproduced : result; }

    const std::string& Event(int index) const {
        static const std::string empty;
        const std::vector<std::string>& v = w.texts->adventureEvents;
        return size_t(index) < v.size() ? v[size_t(index)] : empty;
    }

    // normalDialog(text, type, x, y, iconType1, icon1, iconType2, icon2, special, timeout, iconType3, icon3): recorded
    // in that order (no third icon here); the window manager's m_dialogReturn after it. nullopt: no answer
    // (kNotReproduced).
    std::optional<int32_t> Dialog(const std::string& text, int32_t type, int32_t it1 = -1, int32_t i1 = 0,
                                  int32_t it2 = -1, int32_t i2 = 0, int32_t special = -1, int32_t timeout = 0,
                                  int32_t x = -1, int32_t y = -1) {
        game::EndGameDialog d;
        d.text = text;
        d.args = {type, x, y, it1, i1, it2, i2, special, timeout, -1, 0};
        if (w.dialogs) w.dialogs->push_back(d);
        if (!w.answer) return std::nullopt;
        // host: answer — normalDialog 0x4f6570 (the host shows the recorded box: App::ShowRecordedDialog)
        return w.answer(d);
    }
    // normalDialog with every argument after the text, in its order (type, x, y, two icons, special, timeout, the third
    // icon).
    std::optional<int32_t> DialogArgs(const std::string& text, const std::array<int32_t, 11>& args) {
        game::EndGameDialog d;
        d.text = text;
        d.args = args;
        if (w.dialogs) w.dialogs->push_back(d);
        if (!w.answer) return std::nullopt;
        // host: answer — normalDialog 0x4f6570 (the host shows the recorded box: App::ShowRecordedDialog)
        return w.answer(d);
    }
    // advManager::bvResMsg(text, resource, amount) 0x416060 (ENG 0x415fc0): the bottom view's resource message
    // (recorded as a dialog of type kBottomViewMessage with the resource and amount; no answer).
    void BottomViewMessage(const std::string& text, int32_t resource, int32_t amount) {
        game::EndGameDialog d;
        d.text = text;
        d.args = {kBottomViewMessage, resource, amount, 0, 0, 0, 0, 0, 0, 0, 0};
        if (w.dialogs) w.dialogs->push_back(d);
        if (w.bottomViewMessage) w.bottomViewMessage(text, resource, amount);
    }
    // One of dispatchEvent's screen calls (VisitWorld::screen), recorded call by call.
    void Screen(VisitWorld::ScreenCall call) {
        auto record = [this](std::array<int32_t, 11> args) {
            game::EndGameDialog d;
            d.args = args;
            if (w.dialogs) w.dialogs->push_back(d);
        };
        constexpr int32_t kAdventureSet = 1, kEyeDelayMs = 2000;
        switch (call) {
        case VisitWorld::ScreenCall::kAdventurePointer:
            record({kScreenSetPointer, 0, kAdventureSet});
            record({kScreenShowPointer, 1});
            break;
        case VisitWorld::ScreenCall::kRedraw:
        case VisitWorld::ScreenCall::kMonsterRedraw:
            record({kScreenCompleteDraw, 0});
            record({kScreenUpdateScreen, 0, 0});
            break;
        case VisitWorld::ScreenCall::kHeroLocators: record({kScreenHeroLocators, -1, 1, 1}); break;
        case VisitWorld::ScreenCall::kHeroLocatorsQuiet: record({kScreenHeroLocators, -1, 0, 0}); break;
        case VisitWorld::ScreenCall::kBottomView: record({kScreenBottomView, 1, 1, 1}); break;
        case VisitWorld::ScreenCall::kHeroLocator: record({kScreenHeroLocator, -1, 1, 1}); break;
        case VisitWorld::ScreenCall::kEyeView: {
            const uint32_t o = w.context->adv->radarOrigin;
            record({kScreenCompleteDraw, 0});
            record({kScreenUpdateRadar, 1, 1, 0, 0, 0, int32_t(o & kPointXMask),
                    int32_t((o & kPointYMask) >> kPointYShift), int32_t((o & kPointZMask) >> kPointZShift)});
            record({kScreenUpdateScreen, 0, 0});
            // host: screen — GameTime::get GOG 0x4f82e0 and delayTil: the 2 s pause (recorded as kScreenDelay).
            record({kScreenDelay, kEyeDelayMs});
            break;
        }
        }
        if (w.screen) w.screen(call);
    }
    // overrideBottomView(BOTTOM_VIEW_DEFAULT, -1) 0x415d60 and updBottomView(0, 1, 1) 0x415de0: a human's visit puts
    // the bottom view back to the hero before its question (the screen's part: VisitWorld::bottomViewDefault).
    void BottomViewDefault() {
        if (w.bottomViewDefault) w.bottomViewDefault();
    }
    // A message (type 1) whose answer is not read.
    int Message(const std::string& text, int32_t it1 = -1, int32_t i1 = 0, int32_t it2 = -1, int32_t i2 = 0) {
        return Dialog(text, 1, it1, i1, it2, i2) ? 0 : Refuse("a dialog without an answer");
    }
    // A message at one of HD.TE's 94 hooked `CALL normalDialog` sites (engSite: the call's ENG address, the return
    // address HD's handler 0x010b2870 dispatches on). Options::Hd::skipMapMessages off: Message. On: no box, HD's
    // status line (object_visit_hd.cpp). extra: what HD's code patches stored for the site (the shrine's spell at
    // 0x4a52b9, the witch hut's skill at 0x4a7d0e).
    int MapMessage(uint32_t engSite, const std::string& text, int32_t it1 = -1, int32_t i1 = 0, int32_t it2 = -1,
                   int32_t i2 = 0, int32_t extra = 0);
    // HD's three skipped questions (the LoHooks of Options::Hd::skipMapMessages): true when the question is skipped
    // (mouseManager::showPointer(1) and on as if accepted).
    bool HdSkipsQuestion() const;

    // hero::getPrimarySkill: attack and defence 0..99, power and knowledge 1..99.
    int32_t Primary(int k) const {
        const int8_t v = h.primarySkill[k];
        return v > 99 ? 99 : v > 0 ? v : k >= 2 ? 1 : 0;
    }
    // hero::adjustPrimarySkill(skill, amount): byte arithmetic.
    // The primary skill gains of the visitors (+1, +2) and the seer huts, with the mod's FixPrimaryOverflow (SoD_SP's
    // LoHooks on each store; mod::AddPrimary).
    void AdjustPrimary(int k, int amount) { h.primarySkill[k] = mod::AddPrimary(h.primarySkill[k], int8_t(amount)); }

    // g_currentPlayer's record (NULL: nullptr).
    map::PlayerState* Current() {
        if (w.currentPlayer < 0 || w.currentPlayer >= map::kPlayerCount) return nullptr;
        return &g.players[size_t(w.currentPlayer)];
    }
    VisitState::Player* CurrentVisits() {
        if (w.currentPlayer < 0 || w.currentPlayer >= map::kPlayerCount) return nullptr;
        return &g.visits.players[size_t(w.currentPlayer)];
    }

    std::optional<int32_t> AiValue() {
        if (!w.aiValue) return std::nullopt;
        // host: aiValue — aiValueOfEvent(hero, point) GOG 0x52bd10 (moveCost 0; play::AiTurn binds AiValueOfEvent).
        return w.aiValue(hero, point);
    }
    // hero::getExperienceIncrement(level): getExperience(level + 1) - getExperience(level).
    std::optional<int32_t> ExperienceIncrement() const {
        // Inlined here: hero::getExperienceIncrement GOG 0x4da420.
        if (!w.level || !w.level->constants) return std::nullopt;
        const std::optional<int32_t> next = game::ExperienceForLevel(h.level + 1, *w.level->constants);
        const std::optional<int32_t> now = game::ExperienceForLevel(h.level, *w.level->constants);
        if (!next || !now) return std::nullopt;
        return int32_t(uint32_t(*next) - uint32_t(*now));
    }

    // The visit of an object of the type (dispatchEvent's cell->type, read before its mobilizeCurrHero).
    int Dispatch(int32_t type);

    // The map and the hero (object_visit_pickups.cpp).
    int EraseObject(map::MapCell& c, uint32_t at, bool record);
    int EraseAndFizzle(int sound = int(FizzleSound::kPickup));
    // hero::giveResource GOG 0x4e3600 as the visits call it (it hides adv::GiveResource in the members): the owner's
    // resources, then the resource bar for the current player (the context's resourceDisplay).
    bool GiveResource(map::NewMapGame& game, const HeroState& who, int32_t resource, int32_t amount);
    int FizzleCenter(int sound);
    int GiveArtifact(int32_t id, int32_t extra = -1);  // hero::giveArtifact(art, 1, 1)
    int AiEquip();                                      // aiEquipArtifacts unless human
    int GiveExperience(int32_t amount, bool check);     // hero::giveExperience(amount, check, 1)
    int CheckLevel();
    std::optional<double> ExperienceBonusFactor();
    std::string ArtifactName(int32_t id) const;
    std::string SpellName(int32_t id) const;
    std::string ResourceLower(int32_t resource) const;
    int32_t SpellLevel(int32_t spell) const;

    // The moves (object_visit_moves.cpp).
    int BoatMovement();
    int Boat();
    int Anchor();
    int CheckAdjacentMon();
    std::optional<bool> RandomLith(const std::vector<uint32_t>& pool, int32_t exitType, uint32_t poolExcluded,
                                   uint32_t& result);
    std::optional<bool> WogLith(int32_t exitType);
    std::vector<uint32_t> wogExits_;  // SoD_SP's WoG monolith exits (WogLith)
    int TeleportOut(uint32_t to, bool stop);
    int Monolith(bool twoWay);
    int Whirlpool();
    int SubterraneanGate();
    int CoverOfDarkness();

    // The computer's purchases and the obelisk (object_visit.cpp).
    int University();
    int HillFort();
    int WarFactory();
    int BlackMarket();
    int Obelisk();
    int ViewPuzzle();
    int AltarOfSacrifice();
    int Cartographer();
    int Tavern();
    int MarketWindow(VisitWindows::MarketKind kind);
    int DenOfThieves();

    // The battles (object_visit_combat.cpp).
    VisitWorld::ArmyPlace rightPlace;  // the next DoCombat's (set by its caller, taken by HumanCombat)
    int DoCombat(int32_t rightPlayer, int32_t rightTown, int32_t rightHero, combat::AiArmy& rightArmy, int32_t seed,
                 int& winner, bool townArmy = false, bool alternateLayout = false);
    int HumanCombat(int32_t rightPlayer, int32_t rightTown, int32_t rightHero, combat::AiArmy& rightArmy, int32_t seed,
                    int& winner, bool townArmy, bool alternateLayout);
    int HeroLosesInPlay(int32_t id, int32_t sound);
    // A battle with a human side resolved by humanQuickCombat (the stands' quick path): the original runs it in
    // doCombat's visible branch, where g_completeDrawEnabled is 1 (heroLoses' fizzle sound reads it).
    bool humanQuickBattle = false;
    // doCombat's remote battle (a computer's attack on another machine's human): the wait and receiveHeroTownData
    // with the copies back; nullopt refused (w.refused says why).
    std::optional<VisitWorld::HumanBattleResult> RemoteBattle(const VisitWorld::HumanBattle& in, combat::AiArmy& rightArmy);
    int FightArmy(int32_t rightPlayer, map::Army& army, int& winner);
    std::optional<combat::AiCombatWorld> CombatWorld() const;  // aiCombat with the game's fields
    std::optional<int32_t> CellSpecial() const;                 // getSpecialTerrain of the point's cell
    int CombatMonsterEvent(int32_t type, int32_t& number, int32_t type2, int32_t number2, int32_t groups2,
                           int32_t type3, int32_t number3, int32_t groups3, int& winner);

    // The wandering monsters (object_visit_monsters.cpp).
    std::string CreatureName(int32_t type, bool plural) const;
    // armyGroup::getArmySizeName(count, form) ("" without the texts) and genrltxt.txt's line ("" past the file).
    std::string ArmySizeName(int32_t count, int form) const;
    std::string General(int line) const;
    // The guards' prompt of a human (a dialog of type 2): 1 accepted, 0 not, -1 refused.
    int GuardsPrompt(const std::string& text, bool declineOnly);
    // doCustomArtifact's prompt over a treasure's guards (genrltxt.txt 421 with the list).
    std::string GuardsListPrompt(const map::Army& guards);
    bool ArmyAdd(int32_t type, int32_t amount);
    int JoinOverflow(int32_t type, int32_t amount);
    int32_t LikeModifier(int32_t creature) const;
    int MonstersGiveReward();
    int MonsterWin();
    int MonstersFight();
    int MonstersFlee();
    int MonstersJoin(bool wantToFight, bool& joined);
    std::optional<bool> AiBribeMonsters(int32_t type, int32_t amount, int32_t cost);
    int MonstersSellOut(bool wantToFight, bool& joined);
    int WanderingMonster();

    // Heroes and towns (object_visit_heroes.cpp).
    int Hero();
    int HeroMeet();
    int TownEvent();
    int TownEventOf(int32_t town);
    int TownTail(int32_t town);

    // The seer huts and the quest guards (object_visit_quests.cpp).
    const game::SeerHutColumn* QuestColumn(const map::Quest& q);
    std::optional<std::string> TimeLimitText(const map::Quest& q);
    std::optional<std::string> QuestDialogText(const map::Quest& q, const std::string& text);
    std::optional<bool> QuestSatisfied(const map::Quest& q);
    int QuestPictures(const std::string& text, const std::vector<std::pair<int32_t, int32_t>>& pictures);
    std::optional<std::string> QuestListText(const std::string& format, const std::vector<std::string>& items);
    const std::string* QuestColumnText(const map::Quest& q, int k);
    int ExperienceQuestDialog(const map::Quest& q, bool proposal);
    int SkillQuestDialog(const map::Quest& q, bool proposal);
    int PlainQuestDialog(const map::Quest& q, bool proposal);
    int MonsterQuestDialog(const map::Quest& q, bool proposal);
    int ArtifactQuestDialog(const map::Quest& q, bool proposal);
    int CreatureQuestDialog(const map::Quest& q, bool proposal);
    int ResourceQuestDialog(const map::Quest& q, bool proposal);
    int QuestDialog(const map::Quest& q, bool proposal);
    int QuestPayment(map::Quest& q);
    int QuestGuard();
    std::optional<std::pair<int32_t, int32_t>> RewardPicture(const map::SeerHut& hut);
    int GiveSeerReward(const map::SeerHut& hut);
    int SeerHut();

    // The owned objects (object_visit_owned.cpp).
    int Mine();
    int Dwelling();
    int GeneratorEvent(int32_t id);
    int JoinFreeCreatures(map::Dwelling& d, bool joinText, bool& canRecruit);
    int Garrison();
    int Shipyard();
    int RefugeeCamp();
    int Sirens();
    int Prison();
    int Pyramid();

    // The creature banks (object_visit_banks.cpp).
    int CreatureBankEvent(bool humanPlayer);
    int CreatureBank();
    int DragonUtopia();
    int UndeadLair(int question, uint32_t visitedFlag);

    // Pandora's box (object_visit_boxes.cpp).
    int GiveBlackBoxReward(const std::string& text, const map::BlackBox& box, bool& given);
    int PandorasBox();
    int MapEvent();

    // The pickups and treasures (object_visit_pickups.cpp).
    int BorderGuardPass();
    int Campfire();
    int Resource();
    int Flotsam();
    int SeaChest();
    int Survivor();
    int Scholar();
    int TreasureChest();
    int TreasureDialog(int32_t amount);
    int OceanBottle();
    int Sign();
    int Corpse();
    int Wagon();
    int WarriorsTomb();
    int SpellScroll();
    const map::Treasure* TreasureData() const;
    map::BlackBox* BlackBoxOf();
    map::CreatureBank* CreatureBankOf();
    map::University* UniversityOf();
    int GiveCellArtifact();
    int FightForArtifact();
    int PayForArtifact(int textLine, int32_t goldCost, int32_t resourceCost);
    int CustomArtifact();
    int Artifact();
    int WitchHut();
    int TreeOfKnowledge();
    int LearningStone();
    int Shrine(int text, int info);

    // The handlers.
    int PrimarySkillObject(int visitKind, int visitedText, int text, int icon, int skill, int info);
    int Arena();
    int Library();
    int SchoolOfMagic();
    int SchoolOfWar();
    int FountainOfFortune();
    int Idol();
    int Temple();
    int Stables();
    int MagicSpring();
    int MagicWell();
    int LeanTo();
    int MysticalGarden();
    int WaterWheel();
    int Windmill();
    int BorderGuard();
    int Keymaster();
    int Lighthouse();
    int SetVisibilityAround(int32_t radius);
    int HutOfMagi();
};

// The hero record's arrays as the original indexes them, unchecked (a hacked map's ids; game::HeroRecordByte: the
// record's other fields past an array, the neighbouring records past the record). nullopt / false: past the records
// or in a biography.
// hero::isInSpellbook(spell): m_inSpellbook[spell] (+0x3ea).
std::optional<uint8_t> InSpellbookRaw(map::NewMapGame& g, const HeroState& h, int32_t spell);
// hero::addSpell(spell): m_inSpellbook[spell] = 1, then m_availableSpells[spell] = 1 (+0x430).
bool AddSpellRaw(map::NewMapGame& g, HeroState& h, int32_t spell);
// hero::getSecondarySkill(skill): m_skillLevel[skill] (+0xc9), a signed char.
std::optional<int8_t> SecondarySkillRaw(map::NewMapGame& g, const HeroState& h, int32_t skill);
// hero::giveSS(skill, levels): game::LearnSecondarySkill for 0..27, else on the record's bytes
// (game::GiveSecondarySkillRaw). false: past the records.
bool GiveSecondarySkillAny(map::NewMapGame& g, HeroState& h, int32_t skill, int32_t levels);

}  // namespace h3::adv::visit

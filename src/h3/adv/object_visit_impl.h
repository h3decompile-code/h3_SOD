#pragma once
// The internals of the object visits (h3/adv/object_visit.h): one visit's state and the handlers, defined across
// object_visit*.cpp.
#include <array>
#include <optional>
#include <string>

#include "h3/adv/adv_ids.h"
#include "h3/adv/object_visit.h"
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
    // overrideBottomView(BOTTOM_VIEW_DEFAULT, -1) 0x415d60 and updBottomView(0, 1, 1) 0x415de0: a human's visit puts
    // the bottom view back to the hero before its question (the screen's part: VisitWorld::bottomViewDefault).
    void BottomViewDefault() {
        if (w.bottomViewDefault) w.bottomViewDefault();
    }
    // A message (type 1) whose answer is not read.
    int Message(const std::string& text, int32_t it1 = -1, int32_t i1 = 0, int32_t it2 = -1, int32_t i2 = 0) {
        return Dialog(text, 1, it1, i1, it2, i2) ? 0 : Refuse("a dialog without an answer");
    }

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
        return w.aiValue(hero, point);
    }
    // hero::getExperienceIncrement(level): getExperience(level + 1) - getExperience(level).
    std::optional<int32_t> ExperienceIncrement() const {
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
    int EraseAndFizzle();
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
    std::optional<bool> RandomLith(const std::vector<uint32_t>& points, int32_t exitType, uint32_t excluded,
                                   uint32_t& result);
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
    int DoCombat(int32_t rightPlayer, int32_t rightTown, int32_t rightHero, combat::AiArmy& rightArmy, int32_t seed,
                 int& winner, bool townArmy = false, bool alternateLayout = false);
    int HumanCombat(int32_t rightPlayer, int32_t rightTown, int32_t rightHero, combat::AiArmy& rightArmy, int32_t seed,
                    int& winner, bool townArmy, bool alternateLayout);
    int HeroLosesInPlay(int32_t id, int32_t sound);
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

}  // namespace h3::adv::visit

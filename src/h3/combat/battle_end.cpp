#include "h3/combat/battle_end.h"
#include "h3/core/refusal.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>

#include "h3/combat/turn.h"
#include "h3/game/hero_skills.h"
#include "h3/map/player_record.h"
#include "h3/mod/options.h"

namespace h3::combat {

namespace {

constexpr size_t kVictoryPageSize = 8;              // VICTORY_DIALOG_PAGE_SIZE
constexpr int32_t kRowArtifact = 8, kRowSpell = 9;  // VICTORY_DIALOG_ARTIFACT_ROW / SPELL_ROW
constexpr int32_t kTextCapturedArtifact = 31, kTextListAnd = 142, kTextEagleEyeLearns = 222;
constexpr int32_t kPickupSounds = 7;                // pickup01..07.82M

std::string General(const VictoryPageTexts& t, int32_t line) { return t.general ? t.general(line) : std::string(); }

// formatString GOG 0x50c600: vsprintf into a string.
std::string Format(const char* format, ...) {
    va_list args;
    va_start(args, format);
    char buf[4096];
    const int n = std::vsnprintf(buf, sizeof buf, format, args);
    va_end(args);
    return n < 0 ? std::string() : std::string(buf, size_t(n) < sizeof buf ? size_t(n) : sizeof buf - 1);
}

}  // namespace

int32_t PickupSampleRoll(Random& rng) { return rng.Range(1, kPickupSounds); }

std::optional<std::vector<VictoryPage>> EagleEyePages(const std::set<int32_t>& spells, const game::HeroState* winner,
                                                      const VictoryPageTexts& texts, Random& rng, bool drawRolls) {
    std::vector<VictoryPage> pages;
    if (!winner) return pages;
    // "%s" of hero::m_name (+0x23, 13 bytes): a name without its NUL runs on into the record's next fields.
    std::vector<uint8_t> record(game::kHeroStateSize);
    game::HeroToBytes(*winner, record.data());
    constexpr size_t kNameOffset = 0x23;
    size_t end = kNameOffset;
    while (end < record.size() && record[end]) ++end;
    if (end == record.size()) return H3_REFUSED;  // no NUL in the rest of the record: past the hero, not reproduced
    const std::string heroName(reinterpret_cast<const char*>(record.data()) + kNameOffset, end - kNameOffset);
    VictoryPage page;
    for (auto it = spells.begin(); it != spells.end();) {
        const int32_t spell = *it++;
        const std::string name = texts.spellName ? texts.spellName(spell) : std::string();
        if (page.rewards.empty()) {
            page.text = Format(General(texts, kTextEagleEyeLearns).c_str(), heroName.c_str(), name.c_str());
        } else {
            page.text += it == spells.end() || page.rewards.size() == kVictoryPageSize - 1
                             ? General(texts, kTextListAnd)
                             : std::string(", ");
            page.text += name;
        }
        page.rewards.push_back({kRowSpell, spell});
        if (page.rewards.size() == kVictoryPageSize || it == spells.end()) {
            page.text += ".";
            // The sample's name is formatString GOG 0x50c600 ("pickup%02d.82M"); the host plays it and shows the page.
            // not ported here: launchSample GOG 0x59a590, extendedDialog GOG 0x4f7690 — the host's (src/app/combat.cpp).
            if (drawRolls) page.pickupSample = PickupSampleRoll(rng);
            pages.push_back(std::move(page));
            page = VictoryPage();
        }
    }
    return pages;
}

std::vector<VictoryPage> LootedArtifactPages(const std::vector<game::HeroArtifact>& looted, const VictoryPageTexts& texts,
                                             Random& rng, bool drawRolls) {
    std::vector<VictoryPage> pages;
    VictoryPage page;
    for (size_t k = 0; k < looted.size(); ++k) {
        const game::HeroArtifact& a = looted[k];
        page.rewards.push_back({kRowArtifact, int32_t((uint32_t(uint16_t(a.extra)) << 16) | uint16_t(a.id))});
        if (k + 1 == looted.size() || page.rewards.size() == kVictoryPageSize) {
            // not ported here: formatString GOG 0x50c600 ("pickup%02d.82M", the sample's name) — the host's;
            // the host formats and plays the sample and shows the page.
            // not ported here: launchSample GOG 0x59a590, extendedDialog GOG 0x4f7690 — the host's (src/app/combat.cpp).
            if (drawRolls) page.pickupSample = PickupSampleRoll(rng);
            page.text = General(texts, kTextCapturedArtifact);
            pages.push_back(std::move(page));
            page = VictoryPage();
        }
    }
    return pages;
}

namespace {
// doVictory's pages for the local human winner: showEagleEye, then showLootedArtifacts (each page's sRandom(1, 7)).
bool ShowVictoryPages(const Battle& b, int32_t winner, BattleResult& result, BattleEndInputs& in) {
    static const VictoryPageTexts kNoTexts;
    const VictoryPageTexts& t = in.pageTexts ? *in.pageTexts : kNoTexts;
    std::optional<std::vector<VictoryPage>> eagle =
        EagleEyePages(b.eagleEye[size_t(winner)], in.heroes[size_t(winner)], t, *in.level->rng, !in.windowHost);
    if (!eagle) return false;
    result.pages = std::move(*eagle);
    for (VictoryPage& p : LootedArtifactPages(result.looted, t, *in.level->rng, !in.windowHost))
        result.pages.push_back(std::move(p));
    result.dialogPages = int32_t(result.pages.size());
    return true;
}
}  // namespace

namespace {

constexpr int kNecromancySkill = Raw(SecondarySkill::Necromancy), kLearningSkill = Raw(SecondarySkill::Learning),
              kWisdomSkill = Raw(SecondarySkill::Wisdom);
constexpr int32_t kSkeleton = Raw(CreatureId::Skeleton), kWalkingDead = Raw(CreatureId::WalkingDead),
                  kWightType = Raw(CreatureId::Wight), kLich = Raw(CreatureId::Lich);
constexpr int kSpellScroll = Raw(ArtifactId::SpellScroll), kGrail = Raw(ArtifactId::Grail),
              kCloakOfTheUndeadKing = Raw(ArtifactId::CloakOfTheUndeadKing);
constexpr int kNecropolis = Raw(TownType::Necropolis),
              kNecromancyAmplifier = Raw(BuildingId::NecropolisNecromancyAmplifier),
              kGrailBuilding = Raw(BuildingId::Grail);
constexpr uint32_t kBattleTemps = 0x3e31fffc;
constexpr uint32_t kSummoned = 1u << 22;
constexpr uint32_t kCloned = kClone;
// The necromancy bonuses (float immediates).
constexpr float kUndertakerBonus = 0.05f, kVampiresCowlBonus = 0.1f, kDeadMansBootsBonus = 0.15f;
constexpr float kAmplifierBonus = 0.1f, kNecropolisGrailBonus = 0.2f, kCloakBonus = 0.3f;
// The experience for the defeated enemy hero, taken off for a retreat or surrender, added for a won siege.
constexpr int32_t kBattleExperienceBonus = 500;

bool Wears(const game::HeroState& h, int artifact, const CombatContext& c) {
    return game::WearsArtifact(h, artifact, *c.tables);
}

// The specialty factor (level * 0.05 + 1) of a secondary-skill specialty: nullopt when the hero is outside the table.
std::optional<bool> SkillSpecialty(const game::HeroState& h, int skill, const CombatContext& c) {
    if (h.id < 0 || size_t(h.id) >= c.tables->specialties->size()) return H3_REFUSED;
    const game::HeroSpecialty& sp = (*c.tables->specialties)[size_t(h.id)];
    return sp.type == Raw(SpecialtyType::Skill) && sp.bonusId == skill;
}

float Specialty(const game::HeroState& h, float f) {
    return float((double(float(h.level)) * double(kLevelStep) + double(kOneF)) * double(f));
}

bool IsLoot(int32_t id) {
    return id != -1 && id != kGrail && id != Raw(ArtifactId::Spellbook) &&
           (id < Raw(ArtifactId::Catapult) || id > Raw(ArtifactId::FirstAidTent));  // not the war machines
}

// armyGroup::add(type, count, -1): the slot of that type, else the first empty one.
bool GroupAdd(Battle& b, int32_t side, int32_t type, int32_t count) {
    return game::ArmyGroupAdd(b.armyGroupTypes[size_t(side)].data(), b.armyGroupCounts[size_t(side)].data(), type,
                              count);
}

std::optional<int32_t> GainedExperience(const Battle& b, int32_t side, const BattleEndInputs& in,
                                        const CombatContext& c) {
    // Inlined here: combatManager::calculateGainedExperience GOG 0x46a350 (this helper is its body).
    int32_t total = 0;
    for (int i = 0; i < kSideStacks; ++i) {
        const BattleStack& s = b.stacks[size_t(1 - side)][size_t(i)];
        if (s.type == -1 || (s.info.flags & (kSummoned | kSiegeWeapon))) continue;
        const std::optional<CreatureStats> row = CreatureStatsAt(c, s.type);  // the exe's row past the table (UI round 22)
        if (!row) return H3_REFUSED;
        total += (s.startCount - s.count) * row->hitPoints;
    }
    if (b.field.heroes[size_t(1 - side)]) total += kBattleExperienceBonus;
    if (in.retreated || in.surrendered) total -= kBattleExperienceBonus;
    if (b.field.hasTown && side == 0) total += kBattleExperienceBonus;
    const game::HeroState* h = in.heroes[size_t(side)];
    if (!h) return total;
    const std::optional<double> f = ExperienceBonusFactor(*h, c);
    if (!f) return H3_REFUSED;
    return Ftol(*f * double(float(total)));
}

void RaiseSkeletons(Battle& b, int32_t side, const CombatContext& c) {
    if (b.raisedCount > 0) {
        if (GroupAdd(b, side, b.raisedType, b.raisedCount)) return;
        const int32_t t = b.raisedType;
        // RoE: the elementals have no upgrade.
        const int32_t up = c.mapKind == 0 && t >= Raw(CreatureId::AirElemental) && t <= Raw(CreatureId::WaterElemental)
                               ? -1
                               : game::CreatureUpgrade(t, *c.tables);
        b.raisedType = up;
        b.raisedCount = (b.raisedCount * 2 + 2) / 3;
        if (GroupAdd(b, side, b.raisedType, b.raisedCount)) return;
    }
    b.raisedCount = 0;
}

void LearnSpellFromEagleEye(Battle& b, int32_t side, game::HeroState& h, const CombatContext& c) {
    for (int32_t spell : b.eagleEye[size_t(side)])
        if (Wears(h, Raw(ArtifactId::Spellbook), c) && (*c.spells)[size_t(spell)].level <= h.secSkill[kWisdomSkill] + 2)
            game::AddSpell(h, spell);
}

std::optional<bool> LootDeadHero(int32_t side, BattleEndInputs& in, std::vector<game::HeroArtifact>& looted,
                                 const CombatContext& c) {
    if (in.retreated || in.surrendered) return true;
    game::HeroState* dead = in.heroes[size_t(1 - side)];
    if (!dead) return true;
    game::HeroState& winner = *in.heroes[size_t(side)];
    auto give = [&](const game::HeroArtifact& art) -> std::optional<bool> {
        if (in.owned) {  // hero::giveArtifact GOG 0x4e3070 (art, notify 1, checkWin 0) with the owner's branches
            bool placed = false;
            if (map::GiveArtifactToHero(winner, art, true, false, *in.owned, &placed) != 0) return H3_REFUSED;
            return placed;
        }
        const game::GiveArtifactResult r = game::GiveArtifact(winner, art, *c.tables, *in.heroWorld);
        if (r == game::GiveArtifactResult::NotModelled) return H3_REFUSED;
        return r != game::GiveArtifactResult::None;
    };
    for (int slot = 0; slot < game::kArtifactSlotCount; ++slot) {
        const game::HeroArtifact art = dead->bodyArtifacts[slot];
        if (!IsLoot(art.id)) continue;
        const std::optional<bool> given = give(art);
        if (!given) return H3_REFUSED;
        if (!*given) return true;
        if (!game::RemoveArtifact(*dead, slot, *c.tables)) return H3_REFUSED;
        looted.push_back(art);
    }
    for (int index = game::kBackpackSize - 1; index >= 0; --index) {
        const game::HeroArtifact art = dead->backpack[index];
        if (!IsLoot(art.id)) continue;
        const std::optional<bool> given = give(art);
        if (!given) return H3_REFUSED;
        if (!*given) return true;
        game::RemoveBackpackArtifact(*dead, int16_t(index));
        looted.push_back(art);
    }
    return true;
}

}  // namespace

int32_t NecromancyCreature(const game::HeroState& h, const CombatContext& c) {
    if (Wears(h, kCloakOfTheUndeadKing, c)) {
        const int8_t n = h.secSkill[kNecromancySkill];
        if (n >= Raw(SecondarySkillLevel::Expert)) return kLich;
        if (n >= Raw(SecondarySkillLevel::Advanced)) return kWightType;
        if (n >= Raw(SecondarySkillLevel::Basic)) return kWalkingDead;
    }
    return kSkeleton;
}

std::optional<float> NecromancyFactor(const game::HeroState& h, bool applyLimit, const CombatContext& c,
                                      const LuckMoraleWorld& w) {
    const int8_t skill = h.secSkill[kNecromancySkill];
    float f = c.constants->necromancy[size_t(int(skill) + kSignedByteBias)];
    if (skill > 0) {
        const std::optional<bool> sp = SkillSpecialty(h, kNecromancySkill, c);
        if (!sp) return H3_REFUSED;
        if (*sp) f = Specialty(h, f);
        if (Wears(h, Raw(ArtifactId::AmuletOfTheUndertaker), c)) f = float(double(f) + double(kUndertakerBonus));
        if (Wears(h, Raw(ArtifactId::VampiresCowl), c)) f = float(double(f) + double(kVampiresCowlBonus));
        if (Wears(h, Raw(ArtifactId::DeadMansBoots), c)) f = float(double(f) + double(kDeadMansBootsBonus));
        if (h.owner >= 0) {
            if (h.owner >= map::kPlayerCount) return H3_REFUSED;
            const LuckMoraleWorld::Player& p = w.players[size_t(h.owner)];
            for (int i = 0; i < p.townsCount; ++i) {
                // The list up to the count unchecked: a hacked count reads the record's next fields (player_record.h).
                const std::optional<int8_t> slot = map::PlayerTownAt(p.towns, h.owner, i);
                if (!slot) return H3_REFUSED;
                const int8_t id = *slot;
                if (id < 0 || size_t(id) >= w.towns.size()) return H3_REFUSED;
                const TownBuildings& t = w.towns[size_t(id)];
                if (t.type != kNecropolis) continue;
                auto built = [&](int b) {
                    return ((t.built2[0] & w.masks->mask[b][0]) | (t.built2[1] & w.masks->mask[b][1])) != 0;
                };
                if (built(kNecromancyAmplifier)) f = float(double(f) + double(kAmplifierBonus));
                if (built(kGrailBuilding)) f = float(double(f) + double(kNecropolisGrailBonus));
            }
        }
    } else if (Wears(h, kCloakOfTheUndeadKing, c)) {
        f = float(double(f) + double(kCloakBonus));
    }
    if (applyLimit && f > kOneF) f = 1.0f;
    return f;
}

std::optional<double> ExperienceBonusFactor(const game::HeroState& h, const CombatContext& c) {
    const int8_t skill = h.secSkill[kLearningSkill];
    float f = c.constants->learning[size_t(int(skill) + kSignedByteBias)];
    if (skill > 0) {
        const std::optional<bool> sp = SkillSpecialty(h, kLearningSkill, c);
        if (!sp) return H3_REFUSED;
        if (*sp) f = Specialty(h, f);
    }
    return double(f) + double(kOneF);
}

bool RemoveArtifactById(game::HeroState& h, int32_t artifact, const game::HeroTables& t) {
    if (artifact == kSpellScroll) return false;
    int last = -1;
    for (int i = game::kBackpackSize - 1; i >= 0 && last < 0; --i)
        if (h.backpack[i].id != -1) last = i;
    for (int i = 0; i <= last; ++i)
        if (h.backpack[i].id == artifact) {
            game::RemoveBackpackArtifact(h, int16_t(i));
            return true;
        }
    for (int slot = 0; slot < game::kArtifactSlotCount; ++slot)
        if (h.bodyArtifacts[slot].id == artifact) {
            game::RemoveArtifact(h, slot, t);
            return true;
        }
    return false;
}

void ApplyBattleTemps(game::HeroState& h) {
    h.moraleBonus = 0;
    h.luckBonus = 0;
    h.flags &= ~kBattleTemps;
}

bool UpdateArmyGroup(Battle& b, int32_t side) {
    if (!b.hasArmyGroup[size_t(side)]) return false;
    b.armyGroupTypes[size_t(side)].fill(-1);
    b.armyGroupCounts[size_t(side)].fill(0);
    for (int32_t i = 0; i < b.stackCount[size_t(side)] && i < kStacksPerSide; ++i) {
        const BattleStack& s = b.stacks[size_t(side)][size_t(i)];
        if (s.count <= 0 || (s.info.flags & kStackGone)) continue;
        if (b.playerIds[size_t(side)] != -1 && (s.info.flags & kSummoned)) continue;
        if (s.info.flags & (kCloned | kSiegeWeapon)) continue;
        if (s.slotIndex < 0 || s.slotIndex >= kHeroArmySlots) continue;
        b.armyGroupTypes[size_t(side)][size_t(s.slotIndex)] = s.type;
        b.armyGroupCounts[size_t(side)][size_t(s.slotIndex)] = s.count;
    }
    return true;
}

VictoryObserver g_victoryObserver = nullptr;

// ui only: the results window's part is the host's (app/combat.cpp RunHumanBattle, after DoVictory):
// ui only: TCombatWindow::combatMessage GOG 0x472e90 (the cleared line), mouseManager::setPointer GOG 0x50cca0 and
// ui only: mouseManager::showPointer GOG 0x50d5b0, Bitmap16Bit::Darken GOG 0x44e5f0 and
// ui only: heroWindowManager::updateScreen GOG 0x602bd0 (the darkened field), TCombatResultsWindow GOG 0x4702d0,
// ui only: its doModal GOG 0x471b70 and ~TCombatResultsWindow GOG 0x471a70.
std::optional<BattleResult> DoVictory(Battle& b, int32_t winner, BattleEndInputs& in, const CombatContext& c) {
    // not called here: soundManager::startMP3 GOG 0x59acb0 - the results window's music (g_combatResultMusic); the
    // host starts it before the window (app/combat.cpp), between DoVictory and VictoryAfterWindow.
    if (winner < -1 || winner > 1) return H3_REFUSED;
    if (!b.hasArmyGroup[0] || !b.hasArmyGroup[1]) return H3_REFUSED;  // updateArmyGroup reads a null group
    BattleResult result;
    result.winner = winner;
    const int32_t loser = 1 - winner;
    if (loser == 0 || loser == 2) {
        if (in.heroes[0]) RemoveArtifactById(*in.heroes[0], kGrail, *c.tables);
    }
    if (loser == 1 || loser == 2) {
        if (in.heroes[1]) RemoveArtifactById(*in.heroes[1], kGrail, *c.tables);
    }
    // SoD_SP.ini [other] Development (LoHook 0x476e12, handler 0x10010350 runs this pass itself): clones and summoned
    // stacks (flags 0xc00000) are left out, so none of them is the one creature a wiped side keeps.
    const bool development = mod::SodSp(&mod::Options::SodSp::development);
    constexpr uint32_t kCloneOrSummoned = 0xc00000;
    for (int side = 0; side < kSides; ++side) {
        int32_t surviving = 0, last = -1;
        for (int i = 0; i < kSideStacks; ++i) {
            BattleStack& s = b.stacks[size_t(side)][size_t(i)];
            if (s.type == -1 || s.count <= 0) continue;
            if (development && (s.info.flags & kCloneOrSummoned)) {
                mod::NoteChange("SoD_SP Development: doVictory");
                continue;
            }
            last = i;
            if (s.foreverDead > 0) s.count -= s.foreverDead;
            if (s.count < 0) s.count = 0;
            surviving += s.count;
        }
        if (surviving == 0 && last != -1) b.stacks[size_t(side)][size_t(last)].count = 1;
    }
    b.raisedCount = 0;
    if (winner != -1 && in.heroes[size_t(winner)]) {
        const game::HeroState& h = *in.heroes[size_t(winner)];
        const std::optional<float> f = NecromancyFactor(h, true, c, *in.world);
        if (!f) return H3_REFUSED;
        if (*f > 0.0f) {
            b.raisedType = NecromancyCreature(h, c);
            const int32_t raisedHp = (*c.creatures)[size_t(b.raisedType)].hitPoints;
            bool died = false;
            for (int i = 0; i < kSideStacks; ++i) {
                const BattleStack& s = b.stacks[size_t(loser)][size_t(i)];
                if (s.type == -1) continue;
                const int32_t killed = s.startCount - s.count;
                if (killed <= 0) continue;
                died = true;
                const std::optional<CreatureStats> row = CreatureStatsAt(c, s.type);  // the exe's row past the table (UI round 22)
                if (!row) return H3_REFUSED;
                int32_t hp = row->hitPoints;
                if (hp > raisedHp) hp = raisedHp;
                int32_t raised = Ftol(double(float(hp * killed)) * double(*f) / double(float(raisedHp)));
                if (raised > killed) raised = killed;
                b.raisedCount += raised;
            }
            if (died && b.raisedCount < 1) b.raisedCount = 1;
        }
    }
    UpdateArmyGroup(b, 0);
    UpdateArmyGroup(b, 1);
    if (game::HeroState* d = in.heroes[1]) {
        d->primarySkill[Raw(PrimarySkill::Attack)] = int8_t(b.originalAttack);
        d->primarySkill[Raw(PrimarySkill::Defense)] = int8_t(b.originalDefense);
        d->primarySkill[Raw(PrimarySkill::SpellPower)] = int8_t(b.originalPower);
        if (b.field.hasTown && b.originalMana <= d->spellPoints) d->spellPoints = int16_t(b.originalMana);
    }
    if (winner != -1) {
        if (game::HeroState* h = in.heroes[size_t(winner)]) {
            const std::optional<int32_t> exp = GainedExperience(b, winner, in, c);
            if (!exp) return H3_REFUSED;
            result.experience = *exp;
            if (!b.localHuman[size_t(winner)]) {
                // A hero with an owner chooses its new skills considering its army (in.level outside setup).
                if (!game::GiveExperience(*h, *exp, true, *in.level, true)) return H3_REFUSED;
            }
            RaiseSkeletons(b, winner, c);
            LearnSpellFromEagleEye(b, winner, *h, c);
            if (!LootDeadHero(winner, in, result.looted, c)) return H3_REFUSED;
        }
        if (in.heroes[size_t(winner)]) ApplyBattleTemps(*in.heroes[size_t(winner)]);
        if (in.heroes[size_t(loser)]) ApplyBattleTemps(*in.heroes[size_t(loser)]);
    } else {
        for (game::HeroState* h : in.heroes)
            if (h) ApplyBattleTemps(*h);
    }
    if (g_victoryObserver) g_victoryObserver(b);
    // The UI: freeArmies, the pointer; the results window for the local human winner (another winner's only when
    // not playing solo: drawing). The local human's hero then gets the experience without a level-up check (the
    // adventure map checks it later; the level cap's message is a dialog), and the pages of the spells Eagle Eye
    // learned and of the looted artifacts each play a pickup sound picked by sRandom(1, 7).
    // The UI part is the host's (app/combat.cpp RunHumanBattle, right after this):
    // not called here: combatManager::freeArmies GOG 0x4639e0 (the host's FreeArmies)
    // not called here: combatManager::isQuickCombat GOG 0x46a4a0 (the host's field.hidden tests)
    // Inlined here: game::isLocalHuman GOG 0x4ce970 (b.localHuman: setupCombat's copy for the side's player)
    // g_dialogDeadline and the pages' timeout (L2A-G2-2): 15 s on a network machine without the adventure control
    // (g_remoteOn && !g_thisNetGotAdventureControl), else none; with g_goSolo 2 s (GameTime::get GOG 0x4f82e0 read
    // again).
    {
        constexpr int32_t kNetDialogTimeout = 15000, kSoloDialogTimeout = 2000;
        auto now = [&in] { return in.time ? in.time() : 0u; };
        int32_t timeout = kNetDialogTimeout;
        if (b.options.network && !in.adventureControl) {
            result.dialogDeadline = now() + uint32_t(timeout);
        } else {
            result.dialogDeadline = 0;
            timeout = 0;
        }
        if (b.options.goSolo) result.dialogDeadline = now() + uint32_t(kSoloDialogTimeout);
        result.dialogTimeout = timeout;
    }
    if (winner != -1 && b.playerIds[size_t(winner)] != -1 && b.localHuman[size_t(winner)]) {
        result.resultsWindow = true;
        result.windowSide = winner;
        result.windowExperience = result.experience;
        if (in.windowHost) return result;  // the experience and the pages after the host's window
        if (game::HeroState* h = in.heroes[size_t(winner)]) {
            if (!in.level || !in.level->rng) return H3_REFUSED;
            if (!game::GiveExperience(*h, result.experience, !b.localHuman[size_t(winner)], *in.level, true))
                return H3_REFUSED;
            if (!ShowVictoryPages(b, winner, result, in)) return H3_REFUSED;
        }
    } else if (!b.options.goSolo) {
        result.windowSide = loser;  // the loser's window (no hero's experience)
    }
    return result;
}

bool VictoryAfterWindow(Battle& b, BattleResult& result, BattleEndInputs& in) {
    const int32_t winner = result.windowSide;
    if (!result.resultsWindow || winner < 0 || winner > 1) return true;
    game::HeroState* h = in.heroes[size_t(winner)];
    if (!h) return true;
    if (!in.level || !in.level->rng) return false;
    if (!game::GiveExperience(*h, result.experience, !b.localHuman[size_t(winner)], *in.level, true)) return false;
    return ShowVictoryPages(b, winner, result, in);
}

std::optional<BattleResult> FinishBattle(Battle& b, BattleEndInputs& in, const CombatContext& c) {
    const int32_t side = b.currentActiveSide;
    if (side < 0 || side > 1) return H3_REFUSED;
    b.battleOver = 1;
    b.winner = -1;
    const std::optional<bool> mine = IsWinner(b, side), theirs = IsWinner(b, 1 - side);
    if (!mine || !theirs) return H3_REFUSED;
    if (*mine) b.winner = side;
    if (*theirs) b.winner = b.winner == -1 ? 1 - side : -1;
    if (b.f132b0[0] || b.f132b0[1]) in.retreated = true;
    if (b.f132b2[0] || b.f132b2[1]) in.surrendered = true;
    return DoVictory(b, b.winner, in, c);
}

}  // namespace h3::combat

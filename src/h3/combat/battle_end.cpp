#include "h3/combat/battle_end.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>

#include "h3/combat/turn.h"
#include "h3/game/hero_skills.h"
#include "h3/map/player_record.h"

namespace h3::combat {

namespace {

constexpr size_t kVictoryPageSize = 8;              // VICTORY_DIALOG_PAGE_SIZE
constexpr int32_t kRowArtifact = 8, kRowSpell = 9;  // VICTORY_DIALOG_ARTIFACT_ROW / SPELL_ROW
constexpr int32_t kTextCapturedArtifact = 31, kTextListAnd = 142, kTextEagleEyeLearns = 222;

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

std::optional<std::vector<VictoryPage>> EagleEyePages(const std::set<int32_t>& spells, const game::HeroState* winner,
                                                      const VictoryPageTexts& texts, Random& rng) {
    std::vector<VictoryPage> pages;
    if (!winner) return pages;
    // "%s" of hero::m_name (+0x23, 13 bytes): a name without its NUL runs on into the record's next fields.
    std::vector<uint8_t> record(game::kHeroStateSize);
    game::HeroToBytes(*winner, record.data());
    constexpr size_t kNameOffset = 0x23;
    size_t end = kNameOffset;
    while (end < record.size() && record[end]) ++end;
    if (end == record.size()) return std::nullopt;  // no NUL in the rest of the record: past the hero, not reproduced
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
            page.pickupSample = rng.Range(1, 7);
            pages.push_back(std::move(page));
            page = VictoryPage();
        }
    }
    return pages;
}

std::vector<VictoryPage> LootedArtifactPages(const std::vector<game::HeroArtifact>& looted, const VictoryPageTexts& texts,
                                             Random& rng) {
    std::vector<VictoryPage> pages;
    VictoryPage page;
    for (size_t k = 0; k < looted.size(); ++k) {
        const game::HeroArtifact& a = looted[k];
        page.rewards.push_back({kRowArtifact, int32_t((uint32_t(uint16_t(a.extra)) << 16) | uint16_t(a.id))});
        if (k + 1 == looted.size() || page.rewards.size() == kVictoryPageSize) {
            // The sample's name is formatString GOG 0x50c600 ("pickup%02d.82M"); the host plays it and shows the page.
            // not ported here: launchSample GOG 0x59a590, extendedDialog GOG 0x4f7690 — the host's (src/app/combat.cpp).
            page.pickupSample = rng.Range(1, 7);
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
        EagleEyePages(b.eagleEye[size_t(winner)], in.heroes[size_t(winner)], t, *in.level->rng);
    if (!eagle) return false;
    result.pages = std::move(*eagle);
    for (VictoryPage& p : LootedArtifactPages(result.looted, t, *in.level->rng)) result.pages.push_back(std::move(p));
    result.dialogPages = int32_t(result.pages.size());
    return true;
}
}  // namespace

namespace {

constexpr int kNecromancySkill = 12, kLearningSkill = 21, kWisdomSkill = 7;
constexpr int32_t kSkeleton = 0x38, kWalkingDead = 0x3a, kWightType = 0x3c, kLich = 0x40;
constexpr int kSpellScroll = 1, kGrail = 2, kCloakOfTheUndeadKing = 0x82;
constexpr int kNecropolis = 4, kNecromancyAmplifier = 21, kGrailBuilding = 26;
constexpr uint32_t kBattleTemps = 0x3e31fffc;
constexpr uint32_t kSummoned = 1u << 22;
constexpr uint32_t kCloned = 1u << 23;

bool Wears(const game::HeroState& h, int artifact, const CombatContext& c) {
    return game::WearsArtifact(h, artifact, *c.tables);
}

// The specialty factor (level * 0.05 + 1) of a secondary-skill specialty: nullopt when the hero is outside the table.
std::optional<bool> SkillSpecialty(const game::HeroState& h, int skill, const CombatContext& c) {
    if (h.id < 0 || size_t(h.id) >= c.tables->specialties->size()) return std::nullopt;
    const game::HeroSpecialty& sp = (*c.tables->specialties)[size_t(h.id)];
    return sp.type == 0 && sp.bonusId == skill;
}

float Specialty(const game::HeroState& h, float f) {
    return float((double(float(h.level)) * double(0.05f) + double(1.0f)) * double(f));
}

bool IsLoot(int32_t id) { return id != -1 && id != kGrail && id != 0 && (id < 3 || id > 6); }

// armyGroup::add(type, count, -1): the slot of that type, else the first empty one.
bool GroupAdd(Battle& b, int32_t side, int32_t type, int32_t count) {
    return game::ArmyGroupAdd(b.armyGroupTypes[size_t(side)].data(), b.armyGroupCounts[size_t(side)].data(), type,
                              count);
}

std::optional<int32_t> GainedExperience(const Battle& b, int32_t side, const BattleEndInputs& in,
                                        const CombatContext& c) {
    int32_t total = 0;
    for (int i = 0; i < 20; ++i) {
        const BattleStack& s = b.stacks[size_t(1 - side)][size_t(i)];
        if (s.type == -1 || (s.info.flags & (kSummoned | kSiegeWeapon))) continue;
        const std::optional<CreatureStats> row = CreatureStatsAt(c, s.type);  // the exe's row past the table (UI round 22)
        if (!row) return std::nullopt;
        total += (s.startCount - s.count) * row->hitPoints;
    }
    if (b.field.heroes[size_t(1 - side)]) total += 500;
    if (in.retreated || in.surrendered) total -= 500;
    if (b.field.hasTown && side == 0) total += 500;
    const game::HeroState* h = in.heroes[size_t(side)];
    if (!h) return total;
    const std::optional<double> f = ExperienceBonusFactor(*h, c);
    if (!f) return std::nullopt;
    return Ftol(*f * double(float(total)));
}

void RaiseSkeletons(Battle& b, int32_t side, const CombatContext& c) {
    if (b.raisedCount > 0) {
        if (GroupAdd(b, side, b.raisedType, b.raisedCount)) return;
        const int32_t t = b.raisedType;
        const int32_t up = c.mapKind == 0 && t >= 0x70 && t <= 0x73 ? -1 : game::CreatureUpgrade(t, *c.tables);
        b.raisedType = up;
        b.raisedCount = (b.raisedCount * 2 + 2) / 3;
        if (GroupAdd(b, side, b.raisedType, b.raisedCount)) return;
    }
    b.raisedCount = 0;
}

void LearnSpellFromEagleEye(Battle& b, int32_t side, game::HeroState& h, const CombatContext& c) {
    for (int32_t spell : b.eagleEye[size_t(side)])
        if (Wears(h, 0, c) && (*c.spells)[size_t(spell)].level <= h.secSkill[kWisdomSkill] + 2) game::AddSpell(h, spell);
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
            if (map::GiveArtifactToHero(winner, art, true, false, *in.owned, &placed) != 0) return std::nullopt;
            return placed;
        }
        const game::GiveArtifactResult r = game::GiveArtifact(winner, art, *c.tables, *in.heroWorld);
        if (r == game::GiveArtifactResult::NotModelled) return std::nullopt;
        return r != game::GiveArtifactResult::None;
    };
    for (int slot = 0; slot < game::kArtifactSlotCount; ++slot) {
        const game::HeroArtifact art = dead->bodyArtifacts[slot];
        if (!IsLoot(art.id)) continue;
        const std::optional<bool> given = give(art);
        if (!given) return std::nullopt;
        if (!*given) return true;
        if (!game::RemoveArtifact(*dead, slot, *c.tables)) return std::nullopt;
        looted.push_back(art);
    }
    for (int index = game::kBackpackSize - 1; index >= 0; --index) {
        const game::HeroArtifact art = dead->backpack[index];
        if (!IsLoot(art.id)) continue;
        const std::optional<bool> given = give(art);
        if (!given) return std::nullopt;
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
        if (n >= 3) return kLich;
        if (n >= 2) return kWightType;
        if (n >= 1) return kWalkingDead;
    }
    return kSkeleton;
}

std::optional<float> NecromancyFactor(const game::HeroState& h, bool applyLimit, const CombatContext& c,
                                      const LuckMoraleWorld& w) {
    const int8_t skill = h.secSkill[kNecromancySkill];
    float f = c.constants->necromancy[size_t(int(skill) + 128)];
    if (skill > 0) {
        const std::optional<bool> sp = SkillSpecialty(h, kNecromancySkill, c);
        if (!sp) return std::nullopt;
        if (*sp) f = Specialty(h, f);
        if (Wears(h, 0x36, c)) f = float(double(f) + double(0.05f));
        if (Wears(h, 0x37, c)) f = float(double(f) + double(0.1f));
        if (Wears(h, 0x38, c)) f = float(double(f) + double(0.15f));
        if (h.owner >= 0) {
            if (h.owner >= 8) return std::nullopt;
            const LuckMoraleWorld::Player& p = w.players[size_t(h.owner)];
            for (int i = 0; i < p.townsCount; ++i) {
                // The list up to the count unchecked: a hacked count reads the record's next fields (player_record.h).
                const std::optional<int8_t> slot = map::PlayerTownAt(p.towns, h.owner, i);
                if (!slot) return std::nullopt;
                const int8_t id = *slot;
                if (id < 0 || size_t(id) >= w.towns.size()) return std::nullopt;
                const TownBuildings& t = w.towns[size_t(id)];
                if (t.type != kNecropolis) continue;
                auto built = [&](int b) {
                    return ((t.built2[0] & w.masks->mask[b][0]) | (t.built2[1] & w.masks->mask[b][1])) != 0;
                };
                if (built(kNecromancyAmplifier)) f = float(double(f) + double(0.1f));
                if (built(kGrailBuilding)) f = float(double(f) + double(0.2f));
            }
        }
    } else if (Wears(h, kCloakOfTheUndeadKing, c)) {
        f = float(double(f) + double(0.3f));
    }
    if (applyLimit && f > 1.0f) f = 1.0f;
    return f;
}

std::optional<double> ExperienceBonusFactor(const game::HeroState& h, const CombatContext& c) {
    const int8_t skill = h.secSkill[kLearningSkill];
    float f = c.constants->learning[size_t(int(skill) + 128)];
    if (skill > 0) {
        const std::optional<bool> sp = SkillSpecialty(h, kLearningSkill, c);
        if (!sp) return std::nullopt;
        if (*sp) f = Specialty(h, f);
    }
    return double(f) + double(1.0f);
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
        if (s.slotIndex < 0 || s.slotIndex >= 7) continue;
        b.armyGroupTypes[size_t(side)][size_t(s.slotIndex)] = s.type;
        b.armyGroupCounts[size_t(side)][size_t(s.slotIndex)] = s.count;
    }
    return true;
}

std::optional<BattleResult> DoVictory(Battle& b, int32_t winner, BattleEndInputs& in, const CombatContext& c) {
    if (winner < -1 || winner > 1) return std::nullopt;
    if (!b.hasArmyGroup[0] || !b.hasArmyGroup[1]) return std::nullopt;  // updateArmyGroup reads a null group
    BattleResult result;
    result.winner = winner;
    const int32_t loser = 1 - winner;
    if (loser == 0 || loser == 2) {
        if (in.heroes[0]) RemoveArtifactById(*in.heroes[0], kGrail, *c.tables);
    }
    if (loser == 1 || loser == 2) {
        if (in.heroes[1]) RemoveArtifactById(*in.heroes[1], kGrail, *c.tables);
    }
    for (int side = 0; side < 2; ++side) {
        int32_t surviving = 0, last = -1;
        for (int i = 0; i < 20; ++i) {
            BattleStack& s = b.stacks[size_t(side)][size_t(i)];
            if (s.type == -1 || s.count <= 0) continue;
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
        if (!f) return std::nullopt;
        if (*f > 0.0f) {
            b.raisedType = NecromancyCreature(h, c);
            const int32_t raisedHp = (*c.creatures)[size_t(b.raisedType)].hitPoints;
            bool died = false;
            for (int i = 0; i < 20; ++i) {
                const BattleStack& s = b.stacks[size_t(loser)][size_t(i)];
                if (s.type == -1) continue;
                const int32_t killed = s.startCount - s.count;
                if (killed <= 0) continue;
                died = true;
                const std::optional<CreatureStats> row = CreatureStatsAt(c, s.type);  // the exe's row past the table (UI round 22)
                if (!row) return std::nullopt;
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
        d->primarySkill[0] = int8_t(b.originalAttack);
        d->primarySkill[1] = int8_t(b.originalDefense);
        d->primarySkill[2] = int8_t(b.originalPower);
        if (b.field.hasTown && b.originalMana <= d->spellPoints) d->spellPoints = int16_t(b.originalMana);
    }
    if (winner != -1) {
        if (game::HeroState* h = in.heroes[size_t(winner)]) {
            const std::optional<int32_t> exp = GainedExperience(b, winner, in, c);
            if (!exp) return std::nullopt;
            result.experience = *exp;
            if (!b.localHuman[size_t(winner)]) {
                // A hero with an owner chooses its new skills considering its army (in.level outside setup).
                if (!game::GiveExperience(*h, *exp, true, *in.level)) return std::nullopt;
            }
            RaiseSkeletons(b, winner, c);
            LearnSpellFromEagleEye(b, winner, *h, c);
            if (!LootDeadHero(winner, in, result.looted, c)) return std::nullopt;
        }
        if (in.heroes[size_t(winner)]) ApplyBattleTemps(*in.heroes[size_t(winner)]);
        if (in.heroes[size_t(loser)]) ApplyBattleTemps(*in.heroes[size_t(loser)]);
    } else {
        for (game::HeroState* h : in.heroes)
            if (h) ApplyBattleTemps(*h);
    }
    // The UI: freeArmies, the pointer; the results window for the local human winner (another winner's only when
    // not playing solo: drawing). The local human's hero then gets the experience without a level-up check (the
    // adventure map checks it later; the level cap's message is a dialog), and the pages of the spells Eagle Eye
    // learned and of the looted artifacts each play a pickup sound picked by sRandom(1, 7).
    if (winner != -1 && b.playerIds[size_t(winner)] != -1 && b.localHuman[size_t(winner)]) {
        result.resultsWindow = true;
        result.windowSide = winner;
        result.windowExperience = result.experience;
        if (in.windowHost) return result;  // the experience and the pages after the host's window
        if (game::HeroState* h = in.heroes[size_t(winner)]) {
            if (!in.level || !in.level->rng) return std::nullopt;
            if (!game::GiveExperience(*h, result.experience, !b.localHuman[size_t(winner)], *in.level))
                return std::nullopt;
            if (!ShowVictoryPages(b, winner, result, in)) return std::nullopt;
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
    if (!game::GiveExperience(*h, result.experience, !b.localHuman[size_t(winner)], *in.level)) return false;
    return ShowVictoryPages(b, winner, result, in);
}

std::optional<BattleResult> FinishBattle(Battle& b, BattleEndInputs& in, const CombatContext& c) {
    const int32_t side = b.currentActiveSide;
    if (side < 0 || side > 1) return std::nullopt;
    b.battleOver = 1;
    b.winner = -1;
    const std::optional<bool> mine = IsWinner(b, side), theirs = IsWinner(b, 1 - side);
    if (!mine || !theirs) return std::nullopt;
    if (*mine) b.winner = side;
    if (*theirs) b.winner = b.winner == -1 ? 1 - side : -1;
    if (b.f132b0[0] || b.f132b0[1]) in.retreated = true;
    if (b.f132b2[0] || b.f132b2[1]) in.surrendered = true;
    return DoVictory(b, b.winner, in, c);
}

}  // namespace h3::combat

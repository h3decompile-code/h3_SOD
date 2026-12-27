#include "h3/campaign/campaign_place.h"

#include <array>
#include <cstring>
#include <optional>

#include "h3/combat/ai_order.h"
#include "h3/core/crt.h"
#include "h3/game/hero_skills.h"
#include "h3/map/map_ids.h"
#include "h3/map/overlaid_player.h"  // player_field
#include "h3/map/player_record.h"

namespace h3::campaign {

namespace {

using game::HeroArtifact;
using game::HeroState;

constexpr int32_t kTownObject = content::Raw(content::ObjectType::Town);
constexpr uint16_t kEntranceFlag = 0x1000;
constexpr int kPrimaryArtifactSlots = 16;  // the slots the primary skill copy takes off (not the war machines' 3)
constexpr int kSpellbookSlot = 17;
constexpr int32_t kSpellbook = content::Raw(content::ArtifactId::Spellbook);
constexpr int kPrimarySkillCap = 99;  // hero::getPrimarySkill caps each skill at 99
constexpr int kFirstMagicSkill = content::Raw(content::PrimarySkill::SpellPower);  // power, knowledge: at least 1
constexpr int kKnowledge = content::Raw(content::PrimarySkill::Knowledge);
constexpr int32_t kLastPlayer = game::kPlayerCount - 1;
constexpr uint32_t kLastCrossoverCreature = kCrossoverCreatures - 1;  // the bitset's last index (144)
constexpr uint32_t kLastCrossoverArtifact = kCrossoverArtifacts - 1;  // 143
constexpr int32_t kMutare = content::Raw(content::HeroId::Mutare), kXeron = content::Raw(content::HeroId::Xeron);

int32_t HeroIdOf(const HeroBytes& h) {
    int32_t v;
    std::memcpy(&v, h.data() + 0x1a, 4);
    return v;
}

// hero::getPrimarySkill(i): capped at 99; below 1 it is 0 for attack and defense, 1 for power and knowledge.
int8_t PrimarySkill(const HeroState& h, int i) {
    const int8_t v = h.primarySkill[i];
    return v > kPrimarySkillCap ? int8_t(kPrimarySkillCap) : v > 0 ? v : int8_t(i >= kFirstMagicSkill ? 1 : 0);
}

// A cell by its signed coordinates; nullptr outside the array (the original reads outside the cells).
map::MapCell* CellAt(map::MapBody& body, int32_t x, int32_t y, int32_t z) {
    const int64_t index = (int64_t(z) * body.size + y) * body.size + x;
    if (index < 0 || uint64_t(index) >= body.cells.size()) return nullptr;
    return &body.cells[size_t(index)];
}

// CObject::findTrigger of a placeholder's object, and the object's level. false: not reproduced.
bool PlaceholderTrigger(const map::NewMapGame& g, const map::HeroPlaceholder& ph, int32_t& x, int32_t& y, int32_t& z) {
    const map::MapObjects& mo = g.map.map.objects;
    if (ph.object >= mo.objects.size()) return false;
    const map::MapObject& o = mo.objects[ph.object];
    if (o.templateIndex >= mo.templates.size()) return false;
    map::ObjectReadContext oc;
    oc.mapWidth = g.map.scenario.mapWidth;
    oc.mapHeight = g.map.scenario.mapHeight;
    if (!map::FindTrigger(o, mo.templates[o.templateIndex], oc, x, y)) return false;
    z = o.z;
    return true;
}

// The shared tail of both placements: the trigger cell (x and y as shorts, z the object's byte), one step west off a
// town entrance, the owner's hero list, obscureCell(34), heroOwner, heroMayBeHiredBy and setVisibility(scouting
// radius). The west step reads the cell left of the hero: x - 1 in the 10-bit field must not be negative.
int PlaceTail(HeroState& h, map::HeroPlacement& hp) {
    map::MapBody& body = *hp.towns->body;
    const int32_t left = int32_t(int16_t(uint16_t((uint16_t(h.x) - 1u) << 6))) >> 6;
    if (left >= 0) {
        const int32_t y = int32_t(int16_t(uint16_t(uint16_t(h.y) << 6))) >> 6;
        const int32_t z = int32_t(int16_t(uint16_t(uint16_t(h.z) << 12))) >> 12;
        const map::MapCell* cell = CellAt(body, left, y, z);
        if (!cell) return kNotReproduced;
        if (cell->objectType == kTownObject && (cell->flags & kEntranceFlag)) --h.x;
    }
    if (h.owner < 0 || h.owner > kLastPlayer) return kNotReproduced;  // playersInfo outside; bitset<8> throws past 7
    map::PlayerState& p = (*hp.players)[size_t(h.owner)];
    if (p.heroCount < 0 || size_t(p.heroCount) >= p.heroes.size()) {
        // ADV-F10a: a ninth hero of the colour writes m_heroes[count] over the record's next fields (the tavern heroes,
        // +0x30, the AI type, the puzzle, ...) through the registered record sink; the shipyards' vector refused.
        if (!map::RecordAppend(h.owner, map::kRecordHeroList, 4, p.heroCount, map::player_field::kHeroCount, h.id))
            return kNotReproduced;
    } else {
        p.heroes[size_t(p.heroCount)] = h.id;
        ++p.heroCount;
    }
    if (map::ObscureHeroCell(h, map::kHeroObject, h.id, hp) != 0) return kNotReproduced;
    if (h.id < 0 || h.id >= game::kHeroCount) return kNotReproduced;
    hp.scenario->heroOwner[size_t(h.id)] = uint8_t(h.owner);
    hp.scenario->heroMayBeHiredBy[size_t(h.id)] |= int32_t(1u << h.owner);
    const std::optional<int32_t> radius = game::ScoutingRadius(h, *hp.level.tables, *hp.level.constants);
    if (!radius) return kNotReproduced;
    if (!map::SetVisibility(h.x, h.y, h.z, h.owner, *radius, true, *hp.towns)) return kNotReproduced;
    return 0;
}

// Spell points (getMaxMana: Knowledge 1..99 · 10 · getIntelligencePower, truncated) and movement (getMobility).
int ManaAndMovement(HeroState& h, map::HeroPlacement& hp, bool mana) {
    const game::HeroTables& t = *hp.level.tables;
    if (mana) {
        const int8_t knowledge = h.primarySkill[kKnowledge];
        const int32_t k = knowledge > kPrimarySkillCap ? kPrimarySkillCap : (knowledge > 0 ? knowledge : 1);
        const std::optional<double> power = game::IntelligencePower(h, t);
        if (!power) return kNotReproduced;
        h.spellPoints = int16_t(Ftol(*power * double(float(k * 10))));
    }
    const std::optional<int32_t> mobility = game::CalcMaxMovement(h, t, *hp.world);
    if (!mobility) return kNotReproduced;
    h.movement = *mobility;
    h.maxMovement = *mobility;
    return 0;
}

bool Remove(HeroState& h, int slot, const game::HeroTables& t) {
    return h.bodyArtifacts[slot].id == -1 || game::RemoveArtifact(h, slot, t);
}

}  // namespace

int InitializeCrossoverHero(map::NewMapGame& g, Scenario& sc, CampaignState& s, const map::HeroPlaceholder& ph,
                            const HeroBytes& source, map::HeroPlacement& hp) {
    const game::HeroTables& t = *hp.level.tables;
    const game::HeroWorld& w = *hp.world;
    HeroState src;
    game::HeroFromBytes(source.data(), src);
    if (src.id < 0 || size_t(src.id) >= g.heroes.size()) return kNotReproduced;  // getHero(-1) is NULL
    HeroState& h = g.heroes[size_t(src.id)];
    h.number = 0;
    h.id = src.id;
    if (s.currentCampaign == 9 && (s.currentMap == 0 || s.currentMap == 1)) {
        if (s.results.size() < 2) return kNotReproduced;  // reads past the results
        if (s.results[0].completed || s.results[1].completed) sc.crossoverCreatures.reset();
    }
    if (sc.retainXp) {
        h.experience = src.experience;
        h.level = src.level;
    }
    if (sc.retainPrimary) {
        HeroArtifact saved[kPrimaryArtifactSlots];
        for (int slot = 0; slot < kPrimaryArtifactSlots; ++slot)
            if (h.bodyArtifacts[slot].id != -1) {
                saved[slot] = h.bodyArtifacts[slot];
                if (!game::RemoveArtifact(h, slot, t)) return kNotReproduced;
            }
        for (int slot = 0; slot < kPrimaryArtifactSlots; ++slot)
            if (src.bodyArtifacts[slot].id != -1) {
                if (src.bodyArtifacts[slot].id < 0 || src.bodyArtifacts[slot].id >= game::kArtifactCount)
                    return kNotReproduced;  // reads past the artifact table
                game::EquipArtifact(h, src.bodyArtifacts[slot], slot, t, w);
            }
        for (int i = 0; i < game::kPrimarySkillCount; ++i) h.primarySkill[i] = PrimarySkill(src, i);
        for (int slot = 0; slot < kPrimaryArtifactSlots; ++slot)
            if (!Remove(h, slot, t)) return kNotReproduced;
        for (int slot = 0; slot < kPrimaryArtifactSlots; ++slot)
            if (saved[slot].id != -1) game::EquipArtifact(h, saved[slot], slot, t, w);
    }
    if (sc.retainSecondary) {
        h.secSkillCount = src.secSkillCount;
        std::memcpy(h.secSkill, src.secSkill, sizeof h.secSkill);
        std::memcpy(h.secSkillPosition, src.secSkillPosition, sizeof h.secSkillPosition);
    }
    int32_t tx = 0, ty = 0, tz = 0;
    if (!PlaceholderTrigger(g, ph, tx, ty, tz)) return kNotReproduced;
    h.x = int16_t(tx);
    h.y = int16_t(ty);
    h.z = int16_t(tz);
    h.owner = int8_t(ph.owner);
    h.heroClass = src.heroClass;
    h.patrolRadius = -1;
    h.patrolX = 0xff;
    // strcpy: the bytes after the terminator keep their values. A name without one runs on into the source record's
    // next fields (+0x30 heroClass, ...), written over the same offsets of h up to and including the NUL; a run into
    // the biography's VC6 string (+0x3da) would overwrite h's string pointer (re/notes/oor-hero-names.md).
    {
        const size_t from = game::kHeroNameOffset;
        size_t nul = from;
        while (nul < game::kHeroBiographyOffset && source[nul] != 0) ++nul;
        if (nul >= game::kHeroBiographyOffset) return kNotReproduced;
        std::array<uint8_t, game::kHeroStateSize> hb{};
        game::HeroToBytes(h, hb.data());
        std::memcpy(hb.data() + from, source.data() + from, nul + 1 - from);
        game::HeroFromBytes(hb.data(), h);
    }
    h.picture = src.picture;
    if (g.campaign) {
        if (s.currentCampaign == 8 && s.currentMap == 3 && src.id == kMutare) {
            h.picture = 153;
            for (int i = 0; i < 2; ++i) {
                const int8_t v = h.primarySkill[i];
                h.primarySkill[i] = int8_t((v > kPrimarySkillCap ? kPrimarySkillCap : v > 0 ? v : 0) + 4);
            }
        }
        if (s.currentCampaign == 7 && (s.currentMap == 6 || s.currentMap == 7) && src.id == kXeron) {
            h.patrolRadius = 10;
            h.patrolX = uint8_t(tx);
            h.patrolY = uint8_t(ty);
        }
    }
    for (int i = 0; i < game::kArmySlotCount; ++i) {  // armyGroup::initialize
        h.armyTypes[i] = -1;
        h.armyCounts[i] = 0;
    }
    for (int i = 0; i < game::kArmySlotCount; ++i) {
        const int32_t type = src.armyTypes[i];
        if (type == -1) continue;
        if (uint32_t(type) > kLastCrossoverCreature) return kNotReproduced;  // the bitset's range check throws
        if (sc.crossoverCreatures[size_t(type)]) HeroArmyAdd(h, type, src.armyCounts[i]);
    }
    // Inlined here: armyGroup::getCreatureTotal GOG 0x44ada0 (the hero's army)
    int32_t total = 0;
    for (int i = 0; i < game::kArmySlotCount; ++i)
        if (h.armyTypes[i] != -1) total += h.armyCounts[i];
    if (total == 0 && !game::SetRandomHeroArmies(h, h.id, false, t, w, g.rng)) return kNotReproduced;
    if (sc.retainSpellbook) {
        std::memset(h.learnedSpells, 0, sizeof h.learnedSpells);
        std::memset(h.availableSpells, 0, sizeof h.availableSpells);
        for (int i = 0; i < game::kHeroSpellCount; ++i)
            if (src.learnedSpells[i]) game::AddSpell(h, i);
        if (!sc.retainArtifacts && src.bodyArtifacts[kSpellbookSlot].id == kSpellbook &&
            h.bodyArtifacts[kSpellbookSlot].id == -1)
            game::EquipArtifact(h, HeroArtifact{kSpellbook, -1}, -1, t, w);
    }
    if (sc.retainArtifacts) {
        for (int slot = 0; slot < game::kArtifactSlotCount; ++slot)
            if (!Remove(h, slot, t)) return kNotReproduced;
        for (int slot = 0; slot < game::kArtifactSlotCount; ++slot)
            if (src.bodyArtifacts[slot].id != -1) {
                if (src.bodyArtifacts[slot].id < 0 || src.bodyArtifacts[slot].id >= game::kArtifactCount)
                    return kNotReproduced;
                game::EquipArtifact(h, src.bodyArtifacts[slot], slot, t, w);
            }
        while (game::BackpackArtifactCount(h, true) > 0) {
            const int32_t last = game::LastBackpackIndex(h);
            if (last < 0) return kNotReproduced;  // removeBackpackArtifact(-1) reads before the backpack
            game::RemoveBackpackArtifact(h, int16_t(last));
        }
        for (int k = 0; k < game::kBackpackSize; ++k)
            if (src.backpack[k].id != -1 && game::AddToBackpack(h, src.backpack[k]) < 0) return kNotReproduced;
    } else {
        for (int slot = 0; slot < game::kArtifactSlotCount; ++slot) {
            const HeroArtifact a = src.bodyArtifacts[slot];
            if (a.id == -1) continue;
            if (uint32_t(a.id) > kLastCrossoverArtifact) return kNotReproduced;  // the bitset's range check throws
            if (!sc.crossoverArtifacts[size_t(a.id)]) continue;
            if (!Remove(h, slot, t)) return kNotReproduced;
            game::EquipArtifact(h, a, slot, t, w);
        }
        for (int k = 0; k < game::kBackpackSize; ++k) {
            const HeroArtifact a = src.backpack[k];
            if (a.id == -1) continue;
            if (uint32_t(a.id) > kLastCrossoverArtifact) return kNotReproduced;
            if (sc.crossoverArtifacts[size_t(a.id)] && game::AddToBackpack(h, a) < 0) return kNotReproduced;
        }
    }
    h.isFemale = src.isFemale;
    if (src.customBio) {  // getBiography's C string assigned: the text up to its first NUL
        // Inlined here: hero::getBiography GOG 0x4d8fb0 (its first arm: the flag is set, so the custom text)
        h.customBio = 1;
        h.biography = source.biography.c_str();
    }
    if (ManaAndMovement(h, hp, true) != 0) return kNotReproduced;
    if (PlaceTail(h, hp) != 0) return kNotReproduced;
    s.assigned.push_back(h.id);
    return 0;
}

int PlaceStartingHero(map::NewMapGame& g, const map::HeroPlaceholder& ph, map::HeroPlacement& hp,
                      const StartContext& c) {
    const int32_t owner = int8_t(ph.owner);
    if (owner < 0 || owner > kLastPlayer) return kNotReproduced;  // the town type and heroMaybe read outside
    int32_t hero = ph.hero;
    if (hero == -1) {
        for (int i = 0; i < game::kHeroCount && size_t(i) < g.heroes.size(); ++i)
            g.start.heroClasses[size_t(i)] = g.heroes[size_t(i)].heroClass;
        hero = map::StartingHeroId(g.map.scenario, g.start, g.start.townType[size_t(owner)], owner, g.rng);
    } else if (RehomeHeroSetup(g, hero, c) != 0) {
        return kNotReproduced;
    }
    if (g.start.heroMaybe[size_t(owner)] == -1) g.start.heroMaybe[size_t(owner)] = hero;
    if (hero < 0 || size_t(hero) >= g.heroes.size()) return kNotReproduced;  // getHero(-1) is NULL
    HeroState& h = g.heroes[size_t(hero)];
    game::InitializeHero(h, int16_t(hero), *hp.level.tables, g.rng);
    h.number = 0;
    int32_t tx = 0, ty = 0, tz = 0;
    if (!PlaceholderTrigger(g, ph, tx, ty, tz)) return kNotReproduced;
    h.x = int16_t(tx);
    h.y = int16_t(ty);
    h.z = int16_t(tz);
    h.owner = int8_t(owner);
    if (!game::SetRandomHeroArmies(h, h.id, false, *hp.level.tables, *hp.world, g.rng)) return kNotReproduced;
    if (ManaAndMovement(h, hp, false) != 0) return kNotReproduced;
    return PlaceTail(h, hp);
}

int PlaceCrossoverHeroes(map::NewMapGame& g, Scenario& sc, CampaignState& s, map::HeroPlacement& hp,
                         const StartContext& c) {
    if (sc.options.type == kStartOptionNone) return kNotReproduced;  // no start option: a call through NULL
    const std::optional<int32_t> player = OptionPlayer(sc.options, s.briefingChoice);
    const std::optional<int32_t> slot = CrossoverPoolIndex(sc, s.briefingChoice, s);
    if (!player || !slot) return kNotReproduced;
    if (s.currentMap < 0 || size_t(s.currentMap) >= s.results.size()) return kNotReproduced;
    s.results[size_t(s.currentMap)].index = *slot;
    std::vector<map::HeroPlaceholder> placeholders = g.map.map.objects.placeholders;
    if (placeholders.empty()) return 0;
    combat::Vc6Sort(placeholders, [](const map::HeroPlaceholder& a, const map::HeroPlaceholder& b) {
        return int8_t(a.power) > int8_t(b.power);
    });
    std::vector<HeroBytes> heroes;
    if (*slot >= 0) {
        if (size_t(*slot) >= s.heroPools.size()) return kNotReproduced;
        heroes = s.heroPools[size_t(*slot)];
    }
    size_t last = 0;  // the placeholder the loops looked at last
    for (size_t i = 0; i < placeholders.size(); ++i) {
        last = i;
        const map::HeroPlaceholder& ph = placeholders[i];
        if (ph.hero == -1) continue;
        for (size_t k = heroes.size(); k--;)
            if (HeroIdOf(heroes[k]) == ph.hero) {
                heroes.erase(heroes.begin() + ptrdiff_t(k));
                break;
            }
        // SCampaign::findCrossoverHero: the last pool first, its last hero first. The pool record itself is passed.
        const HeroBytes* found = nullptr;
        for (size_t p = s.heroPools.size(); p-- && !found;)
            for (size_t k = s.heroPools[p].size(); k--;)
                if (HeroIdOf(s.heroPools[p][k]) == ph.hero) {
                    found = &s.heroPools[p][k];
                    break;
                }
        if (found) {
            const HeroBytes source = *found;
            if (InitializeCrossoverHero(g, sc, s, ph, source, hp) != 0) return kNotReproduced;
        }
    }
    if (!heroes.empty())
        for (size_t i = 0; i < placeholders.size(); ++i) {
            last = i;
            const map::HeroPlaceholder& ph = placeholders[i];
            if (ph.hero != -1 || int8_t(ph.owner) != *player) continue;
            if (InitializeCrossoverHero(g, sc, s, ph, heroes.front(), hp) != 0) return kNotReproduced;
            heroes.erase(heroes.begin());
            if (heroes.empty()) break;
        }
    const map::MapHeader& header = g.map.header;
    if (header.LossType() == map::kLossHero) {
        const int32_t lx = int32_t(int16_t(uint16_t(header.U16(0x8c) << 6))) >> 6;
        const int32_t ly = int32_t(int16_t(uint16_t(header.U16(0x90) << 6))) >> 6;
        const int32_t lz = int32_t(int16_t(uint16_t(header.U16(0x94) << 12))) >> 12;
        // Inlined here: NewfullMap::zCell GOG 0x408770 (game::getCell's level offset: CellAt)
        const map::MapCell* cell = CellAt(*hp.towns->body, lx, ly, lz);
        if (!cell) return kNotReproduced;
        if (!(cell->flags & kEntranceFlag) || cell->objectType != map::kHeroObject)
            for (size_t i = 0; i < placeholders.size(); ++i) {
                last = i;
                int32_t tx = 0, ty = 0, tz = 0;
                if (!PlaceholderTrigger(g, placeholders[i], tx, ty, tz)) return kNotReproduced;
                if (tx == lx && ty == ly && tz == lz) return PlaceStartingHero(g, placeholders[i], hp, c);
            }
    }
    if (*player < 0 || *player > kLastPlayer) return kNotReproduced;  // playersInfo outside
    if (g.players[size_t(*player)].heroCount == 0) return PlaceStartingHero(g, placeholders[last], hp, c);
    return 0;
}

void WireNewMapCampaign(map::NewMapContext& ctx, map::NewMapGame& g, Scenario& sc, CampaignState& s,
                        const StartContext& c, BonusContext& bc) {
    // newMap's callbacks answer with map::kNotReproduced.
    auto mapResult = [](int r) { return r == 0 ? 0 : map::kNotReproduced; };
    ctx.campaignScenario = true;
    ctx.doPreLoadCustomization = [&g, &s, c, mapResult]() { return mapResult(DoPreLoadCustomization(g, s, c)); };
    ctx.placeCrossoverHeroes = [&g, &sc, &s, c, mapResult](map::HeroPlacement& hp) {
        return mapResult(PlaceCrossoverHeroes(g, sc, s, hp, c));
    };
    ctx.giveCrossoverArtifacts = [&g, &sc, &s, &bc, mapResult]() {
        bc.currentCampaign = s.currentCampaign;
        bc.currentMap = s.currentMap;
        return mapResult(GiveCrossoverArtifacts(g, sc, s, bc));
    };
}

}  // namespace h3::campaign

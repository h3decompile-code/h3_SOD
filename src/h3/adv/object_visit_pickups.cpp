// The objects a visit takes off the map and the treasures (h3/adv/object_visit.h): advManager::eraseObj 0x4aabb0
// (ENG 0x4aa820) with game::recordEraseObject 0x49c390, eraseAndFizzle 0x49e170 and fizzleCenter 0x4acbb0, and the
// handlers of the pickups, the artifacts and the learning objects that give spells, skills and experience.
#include <cstdarg>
#include <cstdio>

#include "h3/adv/object_visit_impl.h"
#include "h3/adv/pathfinder.h"
#include "h3/core/crt.h"
#include "h3/map/h3m_place.h"
#include "h3/map/newmap_tail.h"
#include "h3/mod/options.h"

namespace h3::adv::visit {

namespace {


// sprintf into the game's text buffer.
std::string FormatC(const char* format, ...) {
    char buf[2048];
    va_list a;
    va_start(a, format);
    std::vsnprintf(buf, sizeof buf, format, a);
    va_end(a);
    return buf;
}

template <class... A>
std::string Format(const std::string& format, A... a) {
    return FormatC(format.c_str(), a...);
}

}  // namespace

std::string Visit::ArtifactName(int32_t id) const {
    const std::vector<game::ArtifactInfo>& a = *w.own->tables->artifacts;
    return id >= 0 && size_t(id) < a.size() ? a[size_t(id)].name : std::string();
}
std::string Visit::SpellName(int32_t id) const {
    const std::vector<game::SpellInfo>& s = *w.own->tables->spells;
    return id >= 0 && size_t(id) < s.size() ? s[size_t(id)].name : std::string();
}
int32_t Visit::SpellLevel(int32_t id) const { return (*w.own->tables->spells)[size_t(id)].level; }
// g_resourceNames' name with its first letter lower-cased (tolower, "C" locale).
std::string Visit::ResourceLower(int32_t resource) const {
    std::string s = w.texts->resources[size_t(resource)];
    if (!s.empty() && s[0] >= 'A' && s[0] <= 'Z') s[0] = char(s[0] - 'A' + 'a');
    return s;
}

std::optional<double> Visit::ExperienceBonusFactor() {
    if (!w.combat) return std::nullopt;
    return combat::ExperienceBonusFactor(h, *w.combat);
}

int Visit::CheckLevel() { return game::CheckLevel(h, *w.level) ? 0 : Refuse("checkLevel"); }

// hero::giveExperience(amount, check, true): the level limit's window opens for a local human (not reproduced).
int Visit::GiveExperience(int32_t amount, bool check) {
    if (w.level->maxHeroLevel > 0 && h.owner >= 0 && h.owner < game::kPlayerCount && w.level->localHuman[size_t(h.owner)])
        return Refuse("giveExperience: the level limit of a local human");
    return game::GiveExperience(h, amount, check, *w.level) ? 0 : Refuse("giveExperience");
}

// hero::giveArtifact(art, 1, 1) 0x4e3070 (ENG 0x4e32e0).
int Visit::GiveArtifact(int32_t id, int32_t extra) {
    const game::HeroWorld hw = map::HeroWorldOf(g, w.own->rus);
    map::OwnedArtifactContext c;
    c.tables = w.own->tables;
    c.world = &hw;
    c.players = &g.players;
    c.header = &g.map.header;
    c.isDead = &g.isDead;
    c.activePlayerSet = w.currentPlayer >= 0;
    c.currentPlayer = w.localPlayer;
    c.bigCampaignIndex = g.bigCampaignIndex;
    c.campaignMapIndex = g.campaignMapIndex;
    // The assembly question to the local player: normalDialog(genrltxt 733 with the combination's name, 2, the icon).
    c.localPlayer = w.own && w.own->localGamePos ? w.own->localGamePos() : w.localPlayer;
    std::optional<int32_t> answer = 0;
    c.askAssembly = [this, &answer](int32_t combination) {
        const std::string& f = size_t(733) < w.texts->general.size() ? w.texts->general[733] : std::string();
        answer = Dialog(Format(f, ArtifactName(combination).c_str()), 2, 8, combination);
        return answer && *answer == kDialogAccept;
    };
    if (w.victory) c.checkArtifactWin = [this] { return game::CheckForArtifactWin(g, *w.victory); };
    // hero::giveArtifact's checkEndGame(0) GOG 0x4e338d after the "acquire the artifact" victory is met.
    c.checkEndGame = [this]() -> int {
        if (!w.own) return kNotReproduced;
        ++w.own->checkEndGameCalls;
        return w.own->checkEndGame ? w.own->checkEndGame() : kNotReproduced;
    };
    game::HeroArtifact a;
    a.id = id;
    a.extra = extra;
    if (id < 0 || size_t(id) >= w.own->tables->artifacts->size()) return Refuse("giveArtifact: an artifact past the table");
    const int r = map::GiveArtifactToHero(h, a, true, true, c);
    if (!answer) return Refuse("giveArtifact: the assembly question without an answer");
    return r == 0 ? 0 : Refuse("giveArtifact");
}

int Visit::AiEquip() {
    if (human) return 0;
    if (!w.aiEquip) return Refuse("aiEquipArtifacts");
    return w.aiEquip(hero) == 0 ? 0 : Refuse("aiEquipArtifacts");
}

// advManager::eraseObj GOG 0x4aabb0 (cell, point, record): the cell's drawn object (+0x24) leaves every cell of its
// template inside the map (its draw entry erased, the cell recalculated), the cell's data becomes −1,
// setupAdjacentMons; with record an erase record of the cell as it was. Nothing for an object index outside the
// objects.
int EraseObj(map::NewMapGame& g, map::MapCell& c, uint32_t at, bool record, int32_t localPlayer,
             const std::vector<game::ObjectTypeTraits>* objectTypes, const char** failed) {
    auto Refuse = [failed](const char* what) {
        if (failed) *failed = what;
        return kNotReproduced;
    };
    const int32_t index = int16_t(c.drawnObject);
    map::MapObjects& s = g.map.map.objects;
    if (index < 0 || size_t(index) >= s.objects.size()) return 0;
    const map::MapObject ob = s.objects[size_t(index)];
    if (ob.templateIndex >= s.templates.size()) return Refuse("eraseObj: a template past the list");
    const map::ObjectTemplate& t = s.templates[ob.templateIndex];
    if (record) {  // Inlined here: game::recordEraseObject GOG 0x49c390
        map::PlayRecord r;
        r.kind = map::PlayRecord::kErase;
        r.player = uint8_t(localPlayer);
        r.erase.point = at;
        r.erase.object = index;
        r.erase.setup = c.setup;
        r.erase.subtype = c.objectSubtype;
        g.playRecords.push_back(r);
    }
    map::MapBody& b = g.map.map.body;
    const int32_t width = g.map.scenario.mapWidth, height = g.map.scenario.mapHeight;
    map::PlaceContext pc;
    pc.body = &b;
    pc.mapWidth = width;
    pc.mapHeight = height;
    SearchWorld sw;
    sw.body = &b;
    sw.objects = &s;
    sw.heroes = &g.heroes;
    sw.towns = &g.towns;
    sw.mapWidth = width;
    sw.mapHeight = height;
    pc.heroes = &g.heroes;
    pc.heroCell = [&sw](game::HeroState& x, bool obscure) { return obscure ? ObscureCell(x, sw) : RestoreCell(x, sw); };
    for (int32_t iy = 0; iy < int8_t(t.height); ++iy) {
        const int32_t y = int32_t(ob.y) - iy;
        if (y < 0 || y >= height) continue;
        for (int32_t ix = 0; ix < int8_t(t.width); ++ix) {
            const int32_t x = int32_t(ob.x) - ix;
            if (x < 0 || x >= width) continue;
            const int64_t i = (int64_t(ob.z) * b.size + y) * b.size + x;
            if (i < 0 || i >= int64_t(b.cells.size())) return Refuse("eraseObj: a cell past the map");
            map::MapCell& cc = b.cells[size_t(i)];
            for (auto e = cc.draws.begin(); e != cc.draws.end(); ++e)
                if (e->object == uint16_t(index)) {
                    cc.draws.erase(e);
                    break;
                }
            if (map::CalculateCellExtra(cc, 0, s, pc) != 0) return Refuse("eraseObj: calculateCellExtra");
        }
    }
    c.setup = 0xffffffffu;
    map::AdjacentMonsterContext ac;
    ac.body = &b;
    ac.mapWidth = width;
    ac.mapHeight = height;
    ac.heroes = &g.heroes;
    ac.boats = &s.boats;
    ac.types = objectTypes;
    if (!objectTypes || map::SetupAdjacentMonsters(ac) != 0) return Refuse("eraseObj: setupAdjacentMons");
    return 0;  // sendMapChange (network play) and setEnvironmentOrigin (the ambient sounds): the screen
}

int Visit::EraseObject(map::MapCell& c, uint32_t at, bool record) {
    const char* why = nullptr;
    return EraseObj(g, c, at, record, w.localPlayer, w.objectTypes, &why) == 0 ? 0 : Refuse(why ? why : "eraseObj");
}

// advManager::fizzleCenter(sound): with g_completeDrawEnabled the pickup sound (1) draws its sample's number.
int Visit::FizzleCenter(int sound) {
    if (w.context->adv->completeDrawEnabled && sound == 1) g.rng.Range(1, 7);
    return 0;
}

// advManager::eraseAndFizzle(cell, point, 1): eraseObj with the record, the pickup's fizzle.
int Visit::EraseAndFizzle() {
    if (EraseObject(*cell, point, true) != 0) return kNotReproduced;
    return FizzleCenter(1);
}

// The Border Guard (inlined): a passed guard is erased.
int Visit::BorderGuardPass() { return EraseAndFizzle(); }

// advManager::doEventCampfire 0x4a1120 (ENG 0x4a0d90): 100 gold per unit of the amount (bits 4.., a word) and the
// amount of the resource (bits 0..3).
int Visit::Campfire() {
    // not ported: advManager::setEnvironmentOrigin GOG 0x4183d0 — the view's origin (UI).
    const int32_t resource = int32_t(cell->setup & 0xf);
    const int32_t qty = int16_t(uint16_t(cell->setup >> 4));
    if (human && Message(Event(23), kGold, qty * 100, resource, qty) != 0) return kNotReproduced;
    if (!GiveResource(g, h, kGold, qty * 100) || !GiveResource(g, h, resource, qty))
        return Refuse("campfire: the hero's owner");
    return EraseAndFizzle();  // then setEnvironmentOrigin for a human (the screen)
}

// advManager::doEventResource 0x4a4be0 (ENG 0x4a4850): the amount (the data; gold ×100) of the subtype's resource;
// a customised pile (bit 31: doCustomResource 0x4a4780) has a message and may have guards.
int Visit::Resource() {
    const int32_t type = cell->objectSubtype;
    if (type < 0 || type > kLastResource) return Refuse("resource: a type past the resources");
    if (cell->setup >> 31) {
        // doCustomResource: the treasure record (bits 19..30), the amount (bits 0..18; gold ×100).
        const uint32_t ti = (cell->setup >> 19) & 0xfff;
        const std::vector<map::Treasure>& ts = g.map.map.objects.treasures;
        if (ti >= ts.size()) return Refuse("resource: a treasure past the list");
        const map::Treasure& tr = ts[ti];
        int32_t amount = int32_t(cell->setup & 0x7ffff);
        if (type == kGold) amount *= 100;
        bool guarded = false;
        if (tr.hasGuards)
            for (const int32_t ty : tr.guards.types) guarded |= ty != -1;
        if (guarded) {
            if (human) {
                // The message (if any) as the prompt; without one the battle follows.
                if (!tr.message.empty()) {
                    BottomViewDefault();
                    const int r = GuardsPrompt(tr.message, false);
                    if (r <= 0) return r < 0 ? kNotReproduced : 0;
                }
            } else {
                const std::optional<int32_t> v = AiValue();
                if (!v) return Refuse("resource: aiValueOfEvent");
                if (*v <= 0) return 0;
            }
            int winner = 0;
            if (FightArmy(-1, g.map.map.objects.treasures[ti].guards, winner) != 0) return kNotReproduced;
            if (winner != 0) return 0;
            if (CheckLevel() != 0) return kNotReproduced;
            if (!GiveResource(g, h, type, amount)) return Refuse("resource: the hero's owner");
            if (human) BottomViewMessage(Format(Event(113), ResourceLower(type).c_str()), type, amount);
            return EraseAndFizzle();
        }
        if (human) {
            if (!tr.message.empty() && Message(tr.message) != 0) return kNotReproduced;
            BottomViewMessage(Format(Event(113), ResourceLower(type).c_str()), type, amount);
        }
        if (!GiveResource(g, h, type, amount)) return Refuse("resource: the hero's owner");
        return EraseAndFizzle();
    }
    const int32_t amount = type == kGold ? int32_t(cell->setup * 100) : int32_t(cell->setup);
    if (!GiveResource(g, h, type, amount)) return Refuse("resource: the hero's owner");
    if (human) BottomViewMessage(Format(Event(113), ResourceLower(type).c_str()), type, amount);
    return EraseAndFizzle();
}

// advManager::doEventFlotsam 0x4a2230 (ENG 0x4a1ea0): by the data 0..3 nothing, 5 wood, 5 wood and 200 gold, 10 wood
// and 500 gold.
int Visit::Flotsam() {
    switch (cell->setup) {
    case 0:
        if (human && Message(Event(51)) != 0) return kNotReproduced;
        break;
    case 1:
        if (human && Message(Event(52), kWood, 5) != 0) return kNotReproduced;
        if (!GiveResource(g, h, kWood, 5)) return Refuse("flotsam: the hero's owner");
        break;
    case 2:
        if (human && Message(Event(53), kWood, 5, kGold, 200) != 0) return kNotReproduced;
        if (!GiveResource(g, h, kWood, 5) || !GiveResource(g, h, kGold, 200)) return Refuse("flotsam: the hero's owner");
        break;
    case 3:
        if (human && Message(Event(54), kWood, 10, kGold, 500) != 0) return kNotReproduced;
        if (!GiveResource(g, h, kWood, 10) || !GiveResource(g, h, kGold, 500))
            return Refuse("flotsam: the hero's owner");
        break;
    default: break;
    }
    return EraseAndFizzle();
}

// advManager::doEventSeaChest 0x4a5030 (ENG 0x4a4ca0): the reward (signed bits 0..2): nothing, 1500 gold, or the
// artifact (signed bits 3..12) and 1000 gold (1500 gold when the backpack is full).
int Visit::SeaChest() {
    int32_t reward = int32_t(cell->setup << 29) >> 29;
    if (reward == 2 && int8_t(h.backpackCount) >= game::kBackpackSize) reward = 1;
    switch (reward) {
    case 0:
        if (human && Message(Event(116)) != 0) return kNotReproduced;
        break;
    case 1:
        if (human && Message(Event(118), kGold, 1500) != 0) return kNotReproduced;
        if (!GiveResource(g, h, kGold, 1500)) return Refuse("sea chest: the hero's owner");
        break;
    case 2: {
        const int32_t art = int32_t(cell->setup << 19) >> 22;
        if (human && Message(Format(Event(117), ArtifactName(art).c_str()), 8, art, 0x24, 1000) != 0)
            return kNotReproduced;
        if (GiveArtifact(art) != 0) return kNotReproduced;
        if (!GiveResource(g, h, kGold, 1000)) return Refuse("sea chest: the hero's owner");
        if (AiEquip() != 0) return kNotReproduced;
        break;
    }
    default: break;
    }
    return EraseAndFizzle();
}

// advManager::doEventSurvivor 0x4a52a0 (ENG 0x4a4f10): the artifact of the data.
int Visit::Survivor() {
    if (int8_t(h.backpackCount) < game::kBackpackSize) {
        const int32_t art = int32_t(cell->setup);
        if (human && Message(Format(Event(125), ArtifactName(art).c_str()), 8, art) != 0) return kNotReproduced;
        if (GiveArtifact(art) != 0 || AiEquip() != 0) return kNotReproduced;
    } else if (human && Message(Event(126)) != 0) {
        return kNotReproduced;
    }
    return EraseAndFizzle();
}

// advManager::doEventScholar 0x4a4dc0 (ENG 0x4a4a30): the award (signed bits 0..2): 2 the spell (signed bits 13..22)
// when it can be learned, 1 the secondary skill (signed bits 6..12) when giveSS takes it, else 0 the primary skill
// (signed bits 3..5).
int Visit::Scholar() {
    const uint32_t d = cell->setup;
    int32_t award = int32_t(d << 29) >> 29;
    if (award == 2) {
        const int32_t spell = int32_t(d << 9) >> 22;
        if (spell < 0 || spell >= game::kHeroSpellCount) return Refuse("scholar: a spell past the spells");
        if (h.learnedSpells[spell] || SpellLevel(spell) > int32_t(h.secSkill[kWisdom]) + 2 ||
            !game::WearsArtifact(h, kSpellbook, *w.own->tables)) {
            award = 0;
        } else {
            if (human && Message(Event(115), 9, spell) != 0) return kNotReproduced;
            game::AddSpell(h, spell);
        }
    }
    if (award == 1) {
        const int32_t skill = int32_t(d << 19) >> 25;
        if (skill < 0 || skill >= game::kSecondarySkillCount) return Refuse("scholar: a skill past the skills");
        if (!game::LearnSecondarySkill(h, skill, 1)) {
            award = 0;
        } else if (human && Message(Event(115), 0x14, int32_t(h.secSkill[skill]) + skill * 3 + 2) != 0) {
            return kNotReproduced;
        }
    }
    if (award == 0) {
        const int32_t primary = int32_t(d << 26) >> 29;
        if (primary < 0 || primary > 3) return Refuse("scholar: a primary skill past the four");
        if (human && Message(Event(115), primary + 0x1f, 1) != 0) return kNotReproduced;
        h.primarySkill[primary] = mod::AddPrimary(h.primarySkill[primary], 1);  // SoD_SP: 0x4a4b7f
    }
    return EraseAndFizzle();
}

// advManager::doTreasureDialog 0x4a6440 (ENG 0x4a60b0): the gold, or its experience _ftol(bonus factor · (float)
// (amount − 500)); a human chooses (accept or the first choice: the gold), the AI by aiChooseResourceOrExperience.
int Visit::TreasureDialog(int32_t amount) {
    const std::optional<double> factor = ExperienceBonusFactor();
    if (!factor) return Refuse("treasure: getExperienceBonusFactor");
    const int32_t experience = Ftol(*factor * double(float(amount - 500)));
    bool gold = false;
    if (human) {
        BottomViewDefault();
        const std::optional<int32_t> r =
            DialogArgs(Event(146), {7, -1, -1, kGold, amount, 0x11, experience, 1, 0, -1, 0});
        if (!r) return Refuse("treasure: a dialog without an answer");
        gold = *r == kDialogAccept || *r == kDialogChoice1;
    } else {
        const std::optional<bool> keep = AiChooseResourceOrExperience(g, h, kGold, amount, experience);
        if (!keep) return Refuse("treasure: aiChooseResourceOrExperience");
        gold = *keep;
    }
    if (gold) return GiveResource(g, h, kGold, amount) ? 0 : Refuse("treasure: the hero's owner");
    return GiveExperience(experience, false);
}

// advManager::doEventTreasure 0x4a6520 (ENG 0x4a6190): the artifact (bit 10; signed bits 0..9) or 1000 gold when
// the backpack is full, else 500 gold per unit of bits 11..14 (a word); then checkLevel.
int Visit::TreasureChest() {
    const uint32_t d = cell->setup;
    if ((d >> 10) & 1) {
        if (int8_t(h.backpackCount) < game::kBackpackSize) {
            const int32_t art = int32_t(d << 22) >> 22;
            if (human && Message(Format(Event(145), ArtifactName(art).c_str()), 8, art) != 0) return kNotReproduced;
            if (GiveArtifact(art) != 0 || AiEquip() != 0) return kNotReproduced;
        } else if (TreasureDialog(1000) != 0) {
            return kNotReproduced;
        }
    } else if (TreasureDialog(int16_t(uint16_t(((d >> 11) & 0xf) * 500))) != 0) {
        return kNotReproduced;
    }
    if (EraseAndFizzle() != 0) return kNotReproduced;
    return CheckLevel();
}

// The Ocean Bottle and the Sign (inlined): a human reads the sign's text (or the random sign of x mod 25); the bottle
// is erased then.
int Visit::OceanBottle() {
    if (!human || cell->setup == 0xffffffffu) return 0;
    if (Sign() != 0) return kNotReproduced;
    return EraseAndFizzle();
}
int Visit::Sign() {
    if (!human || cell->setup == 0xffffffffu) return 0;
    const std::vector<map::Sign>& signs = g.map.map.objects.signs;
    if (cell->setup >= signs.size()) return Refuse("sign: a sign past the list");
    const map::Sign& s = signs[cell->setup];
    if (s.hasMessage) return Message(s.message);
    const int32_t x = PointX(point);
    const std::vector<std::string>& r = w.texts->randomSigns;
    const int32_t k = x % 25;
    if (k < 0 || size_t(k) >= r.size()) return Refuse("sign: a random sign past the list");
    return Message(r[size_t(k)]);
}

// advManager::doEventSkeleton 0x4a5480 (ENG 0x4a50f0): a corpse with its treasure (bit 16) gives the artifact (signed
// bits 6..15), or 1000 gold when the backpack is full; then no treasure and artifact −1; g_currentPlayer's corpses
// (+0xc0) mark the id (bits 0..4).
int Visit::Corpse() {
    const uint32_t id = cell->setup & 0x1f;
    if ((cell->setup >> 16) & 1) {
        if (int8_t(h.backpackCount) < game::kBackpackSize) {
            const int32_t art = int32_t(cell->setup << 16) >> 22;
            if (human && Message(Event(37) + " " + ArtifactName(art), 8, art) != 0) return kNotReproduced;
            if (GiveArtifact(art) != 0 || AiEquip() != 0) return kNotReproduced;
        } else {
            if (human) {
                const std::vector<std::string>& gen = w.texts->general;
                if (Message(Format("%s.", gen.size() > 47 ? gen[47].c_str() : ""), kGold, 1000) != 0)
                    return kNotReproduced;
            }
            if (!GiveResource(g, h, kGold, 1000)) return Refuse("corpse: the hero's owner");
        }
        cell->setup = ((cell->setup & 0xfffeffe0u) ^ id) | 0xffc0u;
    } else if (human && Message(Event(38)) != 0) {
        return kNotReproduced;
    }
    VisitState::Player* p = CurrentVisits();
    if (!p) return Refuse("corpse: no current player");
    p->corpses |= 1u << (cell->setup & 0x1f);
    return 0;
}

// advManager::doEventWagon 0x4a69b0 (ENG 0x4a6620): while full (bit 13): the artifact (bit 14; signed bits 15..24)
// when the backpack has room, else the amount (bits 0..4) of the resource (signed bits 25..28); then empty.
int Visit::Wagon() {
    SetCellVisited(g, cell->setup, h.owner);
    const uint32_t d = cell->setup;
    if (!((d >> 13) & 1)) {
        if (human) return Message(Event(156));
        return 0;
    }
    if (((d >> 14) & 1) && int8_t(h.backpackCount) < game::kBackpackSize) {
        const int32_t art = int32_t(d << 7) >> 22;
        if (human && Message(Format(Event(155), ArtifactName(art).c_str()), 8, art) != 0) return kNotReproduced;
        if (GiveArtifact(art) != 0 || AiEquip() != 0) return kNotReproduced;
    } else {
        const int32_t resource = int32_t(d << 3) >> 28;
        const int16_t amount = int16_t(d & 0x1f);
        if (human && Message(Event(154), resource, amount) != 0) return kNotReproduced;
        if (!GiveResource(g, h, resource, amount)) return Refuse("wagon: the hero's owner");
    }
    cell->setup &= ~0x2000u;
    return 0;
}

// advManager::doEventWarriorTomb GOG 0x4a7c30 (ENG 0x4a78a0): a human accepts; the AI passes by a tomb its team knows
// (bits 5..12 for g_netLocalGamePos below 8) or without backpack room. A full tomb (bit 0) gives the artifact (signed bits
// 13..22); −3 morale once.
int Visit::WarriorsTomb() {
    if (human) {
        const std::optional<int32_t> r = Dialog(Event(161), 2);
        if (!r) return Refuse("tomb: a dialog without an answer");
        if (*r != kDialogAccept) return 0;
    } else {
        if (int16_t(w.localPlayer) < game::kPlayerCount && ((cell->setup >> 5) & (1u << (w.localPlayer & 31)))) return 0;
        if (int8_t(h.backpackCount) >= game::kBackpackSize) return 0;
    }
    if ((cell->setup & 1) && int8_t(h.backpackCount) < game::kBackpackSize) {
        const int32_t art = int32_t(cell->setup << 9) >> 22;
        if (human && Message(Format(Event(162), ArtifactName(art).c_str()), 8, art) != 0) return kNotReproduced;
        if (GiveArtifact(art) != 0 || AiEquip() != 0) return kNotReproduced;
        cell->setup &= ~1u;
    } else if (human) {
        const std::optional<int32_t> r = DialogArgs(Event(163), {1, -1, -1, 16, 0, 16, 0, -1, 0, 16, 0});
        if (!r) return Refuse("tomb: a dialog without an answer");
    }
    SetCellVisited(g, cell->setup, h.owner);
    if (!(h.flags & hero_flag::kWarriorsTomb)) {
        h.flags |= hero_flag::kWarriorsTomb;
        h.moraleBonus = int8_t(h.moraleBonus - 3);
    }
    return 0;
}

// advManager::doEventSpellScroll 0x4a5ea0 (ENG 0x4a5b10): the scroll (artifact 1) of the spell of the data; a
// customised one (bit 31: doCustomSpellScroll 0x4a5a80) has a message and may have guards.
int Visit::SpellScroll() {
    if (int8_t(h.backpackCount) >= game::kBackpackSize) {
        if (human) return Message(Event(2));
        return 0;
    }
    if (cell->setup >> 31) {
        const uint32_t ti = (cell->setup >> 19) & 0xfff;
        const std::vector<map::Treasure>& ts = g.map.map.objects.treasures;
        if (ti >= ts.size()) return Refuse("scroll: a treasure past the list");
        const map::Treasure& tr = ts[ti];
        const int32_t spell = int32_t(cell->setup & 0xff);
        bool guarded = false;
        if (tr.hasGuards)
            for (const int32_t ty : tr.guards.types) guarded |= ty != -1;
        if (guarded) {
            if (human) {
                // The message (if any) as the prompt; without one the battle follows.
                if (!tr.message.empty()) {
                    const int r = GuardsPrompt(tr.message, false);
                    if (r <= 0) return r < 0 ? kNotReproduced : 0;
                }
            } else {
                const std::optional<int32_t> v = AiValue();
                if (!v) return Refuse("scroll: aiValueOfEvent");
                if (*v <= 0) return 0;
            }
            int winner = 0;
            if (FightArmy(-1, g.map.map.objects.treasures[ti].guards, winner) != 0) return kNotReproduced;
            if (winner != 0) return 0;
            if (CheckLevel() != 0) return kNotReproduced;
            if (human && Message(Format(Event(8), SpellName(spell).c_str()), 9, spell) != 0) return kNotReproduced;
            if (GiveArtifact(1, spell) != 0 || AiEquip() != 0) return kNotReproduced;
            return EraseAndFizzle();
        }
        if (human) {
            const std::string text = !tr.message.empty() ? tr.message : Format(Event(135), SpellName(spell).c_str());
            if (Message(text, 9, spell) != 0) return kNotReproduced;
        }
        if (GiveArtifact(1, spell) != 0 || AiEquip() != 0) return kNotReproduced;
        return EraseAndFizzle();
    }
    const int32_t spell = int32_t(cell->setup);
    if (human && Message(Format(Event(135), SpellName(spell).c_str()), 9, spell) != 0) return kNotReproduced;
    if (GiveArtifact(1, spell) != 0 || AiEquip() != 0) return kNotReproduced;
    return EraseAndFizzle();
}

// advManager::getTreasureData GOG 0x49f040 (cell): the custom treasure of the cell's data bits 19..30. nullptr past the
// list (the original reads past the vector).
const map::Treasure* Visit::TreasureData() const {
    const uint32_t ti = (cell->setup >> 19) & 0xfff;
    const std::vector<map::Treasure>& ts = g.map.map.objects.treasures;
    return ti < ts.size() ? &ts[ti] : nullptr;
}

// advManager::giveArtifact GOG 0x49e8f0 (hero, point, human): the cell's artifact (its subtype) given (hero::giveArtifact
// (art, 1, 1)), the AI equips it, the pickup erased with its fizzle, checkLevel.
int Visit::GiveCellArtifact() {
    // advManager::getCell GOG 0x412bd0: the visit's cell. eraseAndFizzle's fizzleCenter is inlined here in GOG:
    // not ported: advManager::updateScreen GOG 0x40f270, completeDraw GOG 0x40f870, mouseManager::hidePointer GOG
    // 0x50d540 and showPointer GOG 0x50d5b0, heroWindowManager::saveFizzleSourceX GOG 0x602cc0 and fizzleForwardX GOG
    // 0x602dc0 — the fizzle's drawing; launchSample GOG 0x59a590 — sound.
    const int32_t art = cell->objectSubtype;
    if (GiveArtifact(art) != 0 || AiEquip() != 0) return kNotReproduced;
    if (EraseAndFizzle() != 0) return kNotReproduced;
    return CheckLevel();
}

// advManager::fightForArtifact GOG 0x49ea40 (hero, cell, point, human): the defender (signed bits 4..12) and its
// number (bits 17..30). A human is asked (genrltxt.txt 421 with the guards' size and name twice) and told a decline
// (advevent.txt 11); the AI goes on only for a positive aiValueOfEvent. Then combatMonsterEvent; won: checkLevel, a
// human's message (advevent.txt 8 with the artifact's name) and giveArtifact.
int Visit::FightForArtifact() {
    // advManager::getCell GOG 0x412bd0: the visit's cell. not ported: mouseManager::showPointer GOG 0x50d5b0 (drawing
    // only), launchSample GOG 0x59a590 (sound).
    const uint32_t d = cell->setup;
    const int32_t art = cell->objectSubtype;
    const int32_t defender = int32_t(d << 19) >> 23;
    int32_t amount = int32_t((d >> 17) & 0x3fff);
    if (human) {
        const std::string name = CreatureName(defender, true);
        BottomViewDefault();
        const int r = GuardsPrompt(
            FormatText(General(421).c_str(), ArmySizeName(amount, 2).c_str(), name.c_str(), name.c_str()), false);
        if (r < 0) return kNotReproduced;
        if (r == 0) return Message(Event(11));
    } else {
        const std::optional<int32_t> v = AiValue();
        if (!v) return Refuse("artifact: aiValueOfEvent");
        if (*v <= 0) return 0;
    }
    int winner = 0;
    if (CombatMonsterEvent(defender, amount, -1, 0, 0, -1, 0, 0, winner) != 0) return kNotReproduced;
    if (winner != 0) return 0;
    if (CheckLevel() != 0) return kNotReproduced;
    if (human && Message(Format(Event(8), ArtifactName(art).c_str()), 8, art) != 0) return kNotReproduced;
    return GiveCellArtifact();
}

// advManager::payForArtifact GOG 0x49ed50 (hero, cell, point, text, gold, resource cost, human): the resource is the
// signed bits 13..16. A human is asked (the text with the artifact's name and, with a resource cost, the resource's
// name with its first letter lowered) and told a decline (advevent.txt 13); the AI goes on only for a positive
// aiValueOfEvent. Without the gold or the resource a human is told so (advevent.txt 12); else both are paid and
// giveArtifact.
int Visit::PayForArtifact(int textLine, int32_t goldCost, int32_t resourceCost) {
    // advManager::getCell GOG 0x412bd0: the visit's cell.
    const int32_t art = cell->objectSubtype;
    const int32_t resource = int32_t(cell->setup << 15) >> 28;
    if (human) {
        // g_resourceNames[resource] past the seven names reads the exe's pointers beyond the table: refused.
        if (resourceCost > 0 && (resource < 0 || resource > kLastResource))
            return Refuse("artifact: a resource name past the resources");
        const std::string text = resourceCost > 0
                                     ? Format(Event(textLine), ArtifactName(art).c_str(), ResourceLower(resource).c_str())
                                     : Format(Event(textLine), ArtifactName(art).c_str());
        const std::optional<int32_t> a = Dialog(text, 2, 8, art);
        if (!a) return Refuse("artifact: a dialog without an answer");
        if (*a != kDialogAccept) return Message(Event(13));
    } else {
        const std::optional<int32_t> v = AiValue();
        if (!v) return Refuse("artifact: aiValueOfEvent");
        if (*v <= 0) return 0;
    }
    if (h.owner < 0 || h.owner >= game::kPlayerCount) return Refuse("artifact: the hero's owner");
    if (resource < 0 || resource > kLastResource) return Refuse("artifact: a resource past the resources");
    std::array<int32_t, game::kResourceCount>& res = g.players[size_t(h.owner)].resources;
    if (res[kGold] < goldCost || res[size_t(resource)] < resourceCost) {
        if (human) return Message(Event(12));
        return 0;
    }
    res[kGold] -= goldCost;
    res[size_t(resource)] -= resourceCost;
    return GiveCellArtifact();
}

// advManager::doCustomArtifact GOG 0x49f070 (hero, cell, point, human): the treasure (getTreasureData). Guarded (any
// guard stack): a human is asked (the message after the default bottom view, else genrltxt.txt 421 over the guards'
// list), the AI goes on only for a positive aiValueOfEvent; doCombat with the guards; won: checkLevel, a human's message
// (advevent.txt 8) and giveArtifact. Unguarded: a human sees the message or the artifact's artevent.txt line, then
// giveArtifact.
int Visit::CustomArtifact() {
    // advManager::getCell GOG 0x412bd0: the visit's cell; armyGroup::getNumArmies GOG 0x44acc0 inlined (any guard
    // stack). not ported: mouseManager::showPointer GOG 0x50d5b0 (drawing only), launchSample GOG 0x59a590 (sound).
    const int32_t art = cell->objectSubtype;
    const map::Treasure* tr = TreasureData();
    if (!tr) return Refuse("artifact: a treasure past the list");
    bool guarded = false;
    if (tr->hasGuards)
        for (const int32_t ty : tr->guards.types) guarded |= ty != -1;
    if (guarded) {
        if (human) {
            if (!tr->message.empty()) BottomViewDefault();
            const int r = GuardsPrompt(!tr->message.empty() ? tr->message : GuardsListPrompt(tr->guards), false);
            if (r <= 0) return r < 0 ? kNotReproduced : 0;
        } else {
            const std::optional<int32_t> v = AiValue();
            if (!v) return Refuse("artifact: aiValueOfEvent");
            if (*v <= 0) return 0;
        }
        const uint32_t ti = (cell->setup >> 19) & 0xfff;
        int winner = 0;
        if (FightArmy(-1, g.map.map.objects.treasures[ti].guards, winner) != 0) return kNotReproduced;
        if (winner != 0) return 0;
        if (CheckLevel() != 0) return kNotReproduced;
        if (human && Message(Format(Event(8), ArtifactName(art).c_str()), 8, art) != 0) return kNotReproduced;
        return GiveCellArtifact();
    }
    if (human) {
        const std::vector<std::string>& ev = w.texts->artifactEvents;
        const std::string text = !tr->message.empty() ? tr->message
                                 : size_t(art) < ev.size() ? ev[size_t(art)] : std::string();
        if (Message(text, 8, art) != 0) return kNotReproduced;
    }
    return GiveCellArtifact();
}

// advManager::doEventArtifact 0x49f7e0 (ENG 0x49f450): the backpack full: nothing (a human is told); a customised
// artifact (bit 31: doCustomArtifact) or one guarded (bits 0..3 = 6: fightForArtifact); else by the price (signed bits
// 0..3): free (0), bought for 2000 gold (1), Wisdom (2) or Leadership (3) required, bought for 2500 gold and 3 of a
// resource (4) or 3000 gold and 5 (5); other values nothing.
int Visit::Artifact() {
    if (int8_t(h.backpackCount) >= game::kBackpackSize) {
        if (human) return Message(Event(2));
        return 0;
    }
    const uint32_t d = cell->setup;
    const int32_t art = cell->objectSubtype;
    if (d >> 31) return CustomArtifact();
    if ((d & 0xf) == 6) return FightForArtifact();
    const int32_t price = int32_t(d << 28) >> 28;
    // doEventFreeArtifact (inlined): a human sees the artifact's artevent.txt line, then giveArtifact.
    auto freeArtifact = [&]() -> int {
        if (human) {
            const std::vector<std::string>& ev = w.texts->artifactEvents;
            if (Message(size_t(art) < ev.size() ? ev[size_t(art)] : std::string(), 8, art) != 0) return kNotReproduced;
        }
        return GiveCellArtifact();
    };
    // doArtifactSkillRequirement (inlined): without the skill a human is told so and nothing happens.
    auto skillRequired = [&](int skill, int text) -> int {
        if (h.secSkill[skill] == 0) {
            if (human && Message(Format(Event(text), ArtifactName(art).c_str())) != 0) return kNotReproduced;
            return 0;
        }
        return freeArtifact();
    };
    // The jump table's order (0x49fa6c): free, 2000 gold, Wisdom, Leadership, 2500 gold + 3, 3000 gold + 5.
    switch (price) {
    case 0: return freeArtifact();
    case 1: return PayForArtifact(5, 2000, 0);
    case 2: return skillRequired(kWisdom, 3);
    case 3: return skillRequired(kLeadership, 4);
    case 4: return PayForArtifact(6, 2500, 3);
    case 5: return PayForArtifact(7, 3000, 5);
    default: return 0;
    }
}

// advManager::doEventWitchHut 0x4a8080 (ENG 0x4a7cf0): the skill of signed bits 13..19 (−1: none) learned at basic
// when the hero has neither it nor eight skills.
int Visit::WitchHut() {
    const int32_t skill = int32_t(cell->setup << 12) >> 25;
    SetCellVisited(g, cell->setup, h.owner);
    SetInfoFlag(g, kInfoWitchHut, w.localPlayer);
    if (skill == -1) {
        if (human) return Message(Event(190));
        return 0;
    }
    if (skill < 0 || skill >= game::kSecondarySkillCount) return Refuse("witch hut: a skill past the skills");
    const std::vector<std::string>& names = w.texts->secondarySkills;
    const std::string name = size_t(skill) < names.size() ? names[size_t(skill)] : std::string();
    if (h.secSkill[skill]) {
        if (human) return Message(Format(Event(172), name.c_str()));
        return 0;
    }
    if (h.secSkillCount >= 8) {
        if (human) return Message(Format(Event(173), name.c_str()));
        return 0;
    }
    if (human && Message(Format(Event(171), name.c_str()), 20, skill * 3 + 3) != 0) return kNotReproduced;
    game::LearnSecondarySkill(h, skill, 1);
    return 0;
}

// advManager::doEventTreeOfKnowledge 0x4a6710 (ENG 0x4a6380): a level's experience once per hero, free or for 2000
// gold or 10 gems of g_currentPlayer (the price: signed bits 13..15).
int Visit::TreeOfKnowledge() {
    const uint32_t bit = 1u << (cell->setup & 0x1f);
    if (h.visitedObjects[kVisitTree] & bit) {
        if (human) return Message(Event(147));
        return 0;
    }
    SetCellVisited(g, cell->setup, h.owner);
    SetInfoFlag(g, kInfoTreeOfKnowledge, w.localPlayer);
    const std::optional<int32_t> experience = ExperienceIncrement();
    if (!experience) return Refuse("tree: getExperienceIncrement");
    const int32_t price = int32_t(cell->setup << 16) >> 29;
    if (price == 0) {
        if (human && Message(Event(148), 0x11, -1) != 0) return kNotReproduced;
    } else if (price == 1 || price == 2) {
        const int resource = price == 1 ? kGold : kGems;
        const int32_t cost = price == 1 ? 2000 : 10;
        map::PlayerState* p = Current();
        if (!p) return Refuse("tree: no current player");
        if (p->resources[size_t(resource)] < cost) {
            if (human) return Message(Event(price == 1 ? 150 : 152));
            return 0;
        }
        if (human) {
            const std::optional<int32_t> r = Dialog(Event(price == 1 ? 149 : 151), 2, 0x11, -1);
            if (!r) return Refuse("tree: a dialog without an answer");
            if (*r == kDialogDecline) return 0;
        } else {
            const std::optional<bool> keep = AiChooseResourceOrExperience(g, h, resource, cost, *experience);
            if (!keep) return Refuse("tree: aiChooseResourceOrExperience");
            if (*keep) return 0;
        }
        p->resources[size_t(resource)] -= cost;
    }
    if (GiveExperience(*experience, false) != 0) return kNotReproduced;
    h.visitedObjects[kVisitTree] |= bit;
    return CheckLevel();
}

// advManager::doEventTrainingGrounds 0x4a6330 (ENG 0x4a5fa0), the Learning Stone: _ftol(bonus factor · 1000)
// experience once per hero and stone.
int Visit::LearningStone() {
    const uint32_t bit = 1u << (cell->setup & 31);
    if (h.visitedObjects[kVisitLearningStone] & bit) {
        if (human) return Message(Event(144));
        return 0;
    }
    const std::optional<double> factor = ExperienceBonusFactor();
    if (!factor) return Refuse("learning stone: getExperienceBonusFactor");
    const int32_t amount = Ftol(*factor * 1000.0);
    if (human && Message(Event(143), 0x11, amount) != 0) return kNotReproduced;
    if (GiveExperience(amount, false) != 0) return kNotReproduced;
    h.visitedObjects[kVisitLearningStone] |= bit;
    SetInfoFlag(g, kInfoLearningStone, w.localPlayer);
    return CheckLevel();
}

// advManager::doEventShrine 0x4a5610 (ENG 0x4a5280): the spell of signed bits 13..22 when the hero has a spellbook,
// does not know it and has the Wisdom for its level.
int Visit::Shrine(int text, int info) {
    const int32_t spell = int32_t(cell->setup << 9) >> 22;
    if (spell < 0 || spell >= game::kHeroSpellCount) return Refuse("shrine: a spell past the spells");
    std::string result;
    if (human) result = Format("%s'%s'.", Event(text).c_str(), SpellName(spell).c_str());
    SetInfoFlag(g, info, w.localPlayer);
    SetCellVisited(g, cell->setup, h.owner);
    if (h.learnedSpells[spell]) {
        if (!human) return 0;
        return Message(result + Event(174));
    }
    if (!game::WearsArtifact(h, kSpellbook, *w.own->tables)) {
        if (human) return Message(result + Event(131));
        return 0;
    }
    if (SpellLevel(spell) > int32_t(h.secSkill[kWisdom]) + 2) {
        if (human) return Message(result + Event(130));
        return 0;
    }
    if (human && Message(result, 9, spell) != 0) return kNotReproduced;
    game::AddSpell(h, spell);
    return 0;
}

}  // namespace h3::adv::visit

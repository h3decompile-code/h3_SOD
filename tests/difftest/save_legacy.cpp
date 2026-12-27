#include "difftest/save_legacy.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <string>

namespace savetest {

namespace {

using namespace h3::save;
namespace map = h3::map;
namespace game = h3::game;

class Out {
public:
    explicit Out(int32_t version) : v(version) {}
    const int32_t v;
    std::vector<uint8_t> data;

    void Bytes(const void* p, size_t n) {
        const uint8_t* b = static_cast<const uint8_t*>(p);
        data.insert(data.end(), b, b + n);
    }
    void U8(uint32_t x) { data.push_back(uint8_t(x)); }
    void U16(uint32_t x) {
        U8(x);
        U8(x >> 8);
    }
    void U32(uint32_t x) {
        U16(x);
        U16(x >> 16);
    }
    void Zeros(size_t n) { data.insert(data.end(), n, 0); }
    void Str16(const std::string& s) {
        U16(uint32_t(s.size()));
        Bytes(s.data(), s.size());
    }
    void Str32(const std::string& s) {
        U32(uint32_t(s.size()));
        Bytes(s.data(), s.size());
    }
    void Army(const int32_t types[7], const int32_t counts[7]) {
        Bytes(types, 0x1c);
        Bytes(counts, 0x1c);
    }
    void Army(const map::Army& a) { Army(a.types, a.counts); }
};

void MapHeader(Out& o, const map::MapHeader& h) {
    o.Bytes(h.raw.data(), 4);
    o.U8(h.U8(0x04));
    o.Bytes(h.raw.data() + 0x18, 4);
    o.U8(h.U8(0x1c));
    o.Str16(h.name);
    o.Str16(h.description);
    o.U8(h.U8(0x05));
    if (o.v >= 27) o.U8(h.U8(0x0b));
    for (size_t i = 0; i < 8; ++i) {
        const size_t s = map::kSlotOffset + map::kSlotSize * i;
        o.U8(h.U8(s));
        o.U8(h.U8(s + 1));
        o.U8(h.U8(s + 4));
        if (o.v < 28)
            o.U8(h.U16(s + 8));
        else
            o.U16(h.U16(s + 8));
        o.U8(h.U8(s + 0x0a));
        o.U8(h.U8(s + 0x0b));
        if (h.U8(s + 0x0b)) {
            o.U8(h.U16(s + 0x14));
            o.U8(h.U16(s + 0x16));
            o.U8((h.U16(s + 0x16) >> 10) & 0xf);
        }
        o.U8(h.U8(s + 0x1c));
        if (h.I32(s + 0x1c) != -1) {
            o.U8(h.U8(s + 0x20));
            o.Str16(reinterpret_cast<const char*>(h.raw.data() + s + 0x24));
        }
    }
    const uint8_t victory = h.U8(0x30);
    o.U8(victory);
    if (victory != 0xff) {
        o.U8(h.U8(0x31));
        o.U8(h.U8(0x32));
        auto b = [&](size_t off) { o.U8(h.U8(off)); };
        switch (int8_t(victory)) {
        case 0: b(0x34); break;
        case 1:
            b(0x38);
            o.U32(uint32_t(h.I32(0x3c)));
            break;
        case 2:
            b(0x40);
            o.U32(uint32_t(h.I32(0x44)));
            break;
        case 3:
            for (size_t off : {0x48, 0x4c, 0x50, 0x54, 0x55}) b(off);
            break;
        case 4:
        case 6:
            for (size_t off : {0x48, 0x4c, 0x50}) b(off);
            break;
        case 5: b(0x64); break;
        case 7:
            for (size_t off : {0x68, 0x6c, 0x70}) b(off);
            break;
        case 10:
            for (size_t off : {0x34, 0x48, 0x4c, 0x50}) b(off);
            break;
        case 12: o.U32(uint32_t(h.I32(0x74))); break;
        default: break;
        }
    }
    const uint8_t loss = h.U8(0x7c);
    o.U8(loss);
    switch (int8_t(loss)) {
    case 0:
        for (size_t off : {0x80, 0x84, 0x88}) o.U8(h.U8(off));
        break;
    case 1:
        if (o.v == 16) {
            // The hero's position in version 16: the low bytes of the id and its neighbours.
            for (size_t off : {0x98, 0x99, 0x9a}) o.U8(h.U8(off));
        } else {
            o.U16(h.U16(0x98));
        }
        break;
    case 2: o.U16(h.U16(0x9c)); break;
    default: break;
    }
    o.U8(h.U8(0x0c));
    if (h.U8(0x0c)) o.Bytes(h.raw.data() + 0x0d, 8);
    if (o.v < 30) return;
    o.U8(uint32_t(h.customHeroes.size()));
    for (const auto& e : h.customHeroes) {
        o.U8(uint32_t(e.first));
        o.U8(uint32_t(e.second.portrait));
        o.Str32(e.second.name);
        if (o.v >= 31) o.U8(e.second.players);
    }
}

void SetupOptions(Out& o, const std::array<uint8_t, 0x1cc>& q) {
    o.Bytes(q.data(), 8);
    o.Bytes(q.data(), 8);
    o.Bytes(q.data() + 0x10, 0x20);
    o.Bytes(q.data() + 0x30, 8);
    o.U8(q[0x38]);
    o.Bytes(q.data() + 0x39, 0xfb);
    o.Bytes(q.data() + 0x134, 0x64);
    o.Bytes(q.data() + 0x198, 8);
    for (size_t i = 0x1a0; i < 0x1a4; ++i) o.U8(q[i]);
    for (size_t i = 0; i < 8; ++i) o.U8(q[0x1a4 + 4 * i]);
    o.Bytes(q.data() + 0x1c4, 8);
}

void Hero(Out& o, const game::HeroState& h) {
    o.U16(uint32_t(h.x));
    o.U16(uint32_t(h.y));
    o.U16(uint32_t(h.z));
    o.U8(h.isVisible);
    o.U32(h.mixedPosition);
    o.U32(uint32_t(h.objectTypeUnder));
    o.U8(h.objectBelowFlag);
    o.U32(h.objectBelowSetup);
    if (o.v >= 25) {
        o.U8(uint32_t(h.isFemale));
        o.U8(h.customBio);
        o.Str32(h.biography);
    }
    for (int32_t b : {int32_t(h.owner), int32_t(h.patrolRadius), int32_t(h.moraleBonus), int32_t(h.luckBonus),
                      int32_t(h.backpackCount), int32_t(h.disguisePower), int32_t(h.flyPower), int32_t(h.waterwalkPower),
                      int32_t(h.dimDoorCastCount), int32_t(h.visionPower), int32_t(h.id), int32_t(h.heroClass),
                      int32_t(h.picture), int32_t(h.patrolX), int32_t(h.patrolY), int32_t(h.unk47), int32_t(h.unk48),
                      int32_t(h.levelSeed), int32_t(h.unk90)})
        o.U8(uint32_t(b));
    o.U32(uint32_t(h.destX));
    o.U32(uint32_t(h.destY));
    o.U16(uint32_t(h.destZ));
    o.U16(uint32_t(h.unk3f));
    o.U32(uint32_t(h.maxMovement));
    o.U32(uint32_t(h.movement));
    o.U32(uint32_t(h.experience));
    o.U32(uint32_t(h.secSkillCount));
    o.U16(uint32_t(h.spellPoints));
    o.U16(uint32_t(h.level));
    o.U16(uint32_t(h.unk41));
    for (uint32_t v : h.visitedObjects) o.U32(v);
    for (uint32_t v : h.unk7f) o.U32(v);
    o.U32(h.flags);
    o.Army(h.armyTypes, h.armyCounts);
    o.Bytes(h.name, 0xd);
    o.Bytes(h.secSkill, 0x1c);
    o.Bytes(h.secSkillPosition, 0x1c);
    o.Bytes(h.primarySkill, 4);
    o.Bytes(h.learnedSpells, 0x46);
    o.Bytes(h.availableSpells, 0x46);
    o.Bytes(h.bodyArtifacts, o.v <= 30 ? 0x90 : 0x98);
    o.Bytes(h.backpack, 0x200);
    if (o.v >= 32) o.Bytes(h.blockedSlots, 0xf);
    o.U8(h.isSleeping);
    const uint64_t towns = uint64_t(h.visitedTowns[0]) | uint64_t(h.visitedTowns[1]) << 32;
    for (int i = 0; i < 6; ++i) o.U8(uint32_t(towns >> (8 * i)));
}

void Town(Out& o, const game::TownState& t) {
    for (uint32_t b : {uint32_t(t.number), uint32_t(t.owner), uint32_t(t.builtThisTurn), uint32_t(t.unk03),
                       uint32_t(t.type), uint32_t(t.x), uint32_t(t.y), uint32_t(t.z), uint32_t(t.boatX),
                       uint32_t(t.boatY)})
        o.U8(b);
    o.Army(t.garrisonTypes, t.garrisonCounts);
    o.U8(uint32_t(t.garrisonHero));
    o.U8(uint32_t(t.visitingHero));
    o.U8(uint32_t(t.mageLevel));
    o.U8(t.unk32);
    if (o.v >= 25) {
        o.U16(uint32_t(t.name.size()));
        o.Bytes(t.name.data(), t.name.size());
    } else {
        // 13 bytes: the name cut to 12 with its NUL.
        char name[13] = {};
        std::memcpy(name, t.name.data(), t.name.size() < 12 ? t.name.size() : 12);
        o.Bytes(name, 13);
    }
    o.Bytes(t.recruits, 0x1c);
    o.Bytes(t.dwellingBonus, 0x38);
    o.Bytes(t.guildSpells, 5);
    o.Bytes(&t.built, 8);
    o.Bytes(&t.builtIncluded, 8);
    o.Bytes(&t.buildable, 8);
    o.Bytes(t.spells, 0x78);
    uint8_t excluded[0x46] = {};
    for (int i = 0; i < 70; ++i)
        if ((t.excludedSpells[i >> 5] >> (i & 31)) & 1) excluded[i >> 3] |= uint8_t(1 << (i & 7));
    o.Bytes(excluded, 0x46);
    o.U8(uint32_t((t.manaVortex & 1) | (t.mysticPondCount & 7) << 1 | (t.mysticPondType & 0xf) << 4));
    o.U32(uint32_t(t.portalCreature));
    o.U16(uint32_t(t.portalCount));
}

void Player(Out& o, const PlayerRecord& p) {
    const uint8_t* q = p.raw.data();
    o.U8(q[0]);
    o.U8(q[1]);
    o.U8(q[0x04]);
    for (int i = 0; i < 8; ++i) o.U8(q[0x08 + 4 * i]);
    o.U8(q[0x28]);
    o.U8(q[0x2c]);
    o.U8(q[0x30]);
    o.Bytes(q + 0x34, 4);
    o.U8(q[0x38]);
    o.Bytes(q + 0x39, 4);
    o.Bytes(q + 0x3d, 3);
    o.Bytes(q + 0x40, 0x48);
    o.Bytes(q + 0x9c, 0x1c);
    for (size_t off : {0xb8, 0xbc, 0xc0, 0xc4}) o.Bytes(q + off, 4);
    o.U8(q[0x88]);
    if (o.v >= 37) o.Bytes(q + 0xe8, 2);
}

void Quest(Out& o, const map::MapObjects& m, const SaveExtras& x, int32_t index) {
    if (index < 0 || size_t(index) >= m.quests.size()) {
        o.U8(0);
        return;
    }
    const map::Quest& q = m.quests[size_t(index)];
    const QuestTail& t = x.questTails[size_t(index)];
    o.U8(uint32_t(q.type));
    switch (q.type) {
    case 1:
    case 8: o.U16(q.value); break;
    case 2: o.Bytes(q.primary.data(), 4); break;
    case 3:
        o.U16(t.f44);
        if (o.v == 30 || o.v >= 36) o.U8(t.f48);
        break;
    case 4:
        o.U32(t.f44);
        o.U16(t.f48);
        o.U8(t.f4c);
        break;
    case 5:
        o.U8(uint32_t(q.artifacts.size()));
        for (int32_t a : q.artifacts) o.U16(uint32_t(a));
        break;
    case 6:
        o.U8(uint32_t(q.creatureTypes.size()));
        for (size_t i = 0; i < q.creatureTypes.size(); ++i) {
            o.U16(uint32_t(q.creatureTypes[i]));
            o.U32(uint32_t(q.creatureCounts[i]));
        }
        break;
    case 7: o.Bytes(q.resources.data(), 0x1c); break;
    case 9: o.U8(q.value); break;
    default: break;
    }
    o.U8(q.seerHut);
    o.U8(uint32_t(q.textVariant));
    o.U32(uint32_t(q.deadline));
    o.Str32(q.proposal);
    o.Str32(q.progress);
    o.Str32(q.completion);
}

template <class E>
void TimedEvent(Out& o, const E& e) {
    o.Str16(e.text);
    o.Bytes(e.resources, 0x1c);
    o.U8(e.players);
    if (o.v >= 42) o.U8(e.humans);
    o.U8(e.computers);
    o.U16(e.firstDay);
    o.U16(e.period);
}

void FullMap(Out& o, const SaveGameState& s) {
    const map::MapBody& b = s.map.body;
    const int32_t size = s.mapInfo.Size();
    for (int32_t level = 0; level < (s.mapInfo.U8(0x1c) ? 2 : 1); ++level)
        for (size_t k = 0; k < size_t(size) * size_t(size); ++k) {
            const map::MapCell& c = b.cells[size_t(b.size) * size_t(b.size) * size_t(level) + k];
            for (uint32_t v : {uint32_t(c.terrain), uint32_t(c.terrainSprite), uint32_t(c.river),
                               uint32_t(c.riverSprite), uint32_t(c.road), uint32_t(c.roadSprite)})
                o.U8(v);
            o.U16(c.flags);
            o.U16(uint32_t(c.objectType));
            o.U16(uint32_t(c.objectSubtype));
            o.U16(c.drawnObject);
            o.U32(c.setup);
            o.U32(uint32_t(c.draws.size()));
            for (const map::ObjectDraw& d : c.draws) {
                o.U16(d.object);
                o.U8(d.tile);
                o.U8(d.layer);
            }
        }
    const map::MapObjects& m = s.map.objects;
    o.U32(uint32_t(m.templates.size()));
    for (const map::ObjectTemplate& t : m.templates) {
        o.Str16(t.defName);
        o.U8(t.width);
        o.U8(t.height);
        for (uint64_t mask : {t.colors, t.passability, t.shadow, t.entrances}) o.Bytes(&mask, 6);
        o.U16(uint32_t(t.type));
        o.U32(uint32_t(t.subtype));
        o.U8(t.flat);
    }
    o.U32(uint32_t(m.objects.size()));
    for (const map::MapObject& e : m.objects) {
        o.U8(e.x);
        o.U8(e.y);
        o.U8(e.z);
        o.U16(e.templateIndex);
    }
    o.U16(uint32_t(m.blackBoxes.size()));
    for (const map::BlackBox& x : m.blackBoxes) {
        o.U8(x.hasTreasure);
        if (x.hasTreasure) {
            o.Str16(x.treasure.message);
            o.U8(x.treasure.hasGuards);
            if (x.treasure.hasGuards) o.Army(x.treasure.guards);
        }
        o.U32(uint32_t(x.experience));
        o.U32(uint32_t(x.mana));
        o.U8(uint32_t(x.morale));
        o.U8(uint32_t(x.luck));
        for (int32_t v : x.resources) o.U32(uint32_t(v));
        for (uint8_t v : x.primary) o.U8(v);
        o.U8(uint32_t(x.skills.size()));
        for (const auto& e : x.skills) {
            o.U8(uint32_t(e.first));
            o.U8(uint32_t(e.second));
        }
        o.U8(uint32_t(x.artifacts.size()));
        for (int32_t a : x.artifacts) o.U8(uint32_t(a));
        o.U8(uint32_t(x.spells.size()));
        for (int32_t v : x.spells) o.U8(uint32_t(v));
        int stacks = 0;
        while (stacks < 7 && x.creatures.types[stacks] != -1) ++stacks;
        o.U8(uint32_t(stacks));
        for (int k = 0; k < stacks; ++k) {
            if (o.v < 25)
                o.U8(uint32_t(x.creatures.types[k]));
            else
                o.U16(uint32_t(x.creatures.types[k]));
            o.U16(uint32_t(x.creatures.counts[k]));
        }
    }
    o.U16(uint32_t(m.treasures.size()));
    for (const map::Treasure& t : m.treasures) {
        o.Str16(t.message);
        o.U8(t.hasGuards);
        if (t.hasGuards) o.Army(t.guards);
    }
    o.U16(uint32_t(m.monsterMessages.size()));
    for (const map::MonsterMessage& e : m.monsterMessages) {
        o.Str16(e.message);
        for (int32_t v : e.resources) o.U32(uint32_t(v));
        o.U8(uint32_t(e.artifact));
    }
    o.U16(uint32_t(m.seerHuts.size()));
    for (size_t i = 0; i < m.seerHuts.size(); ++i) {
        const map::SeerHut& h = m.seerHuts[i];
        const uint8_t byte12 = i < s.extras.seerHutByte12.size() ? s.extras.seerHutByte12[i] : 0;
        if (o.v < 28) {
            // The legacy hut: an artifact quest (the first artifact of an artifact quest, else none).
            int32_t artifact = -1, row = 0;
            if (h.quest >= 0 && size_t(h.quest) < m.quests.size()) {
                const map::Quest& q = m.quests[size_t(h.quest)];
                if (q.type == 5 && !q.artifacts.empty()) artifact = q.artifacts[0];
                row = q.textVariant;
            }
            o.U32(uint32_t(artifact));
            o.U32(uint32_t(h.rewardType));
            o.U32(uint32_t(h.reward));
            o.U32(uint32_t(h.reward2));
            o.U8(artifact == -1 ? 1 : 0);
            o.U8(byte12);
            o.U8(h.visited);
            o.U8(0);
            o.U8(uint32_t(row));
            o.U8(h.name);
            continue;
        }
        Quest(o, m, s.extras, h.quest);
        o.U32(uint32_t(h.rewardType));
        o.U32(uint32_t(h.reward));
        o.U32(uint32_t(h.reward2));
        o.U8(byte12);
        o.U8(h.visited);
        o.U8(h.name);
    }
    if (o.v >= 25) {
        o.U16(uint32_t(m.questGuards.size()));
        for (const map::QuestGuard& g : m.questGuards) {
            Quest(o, m, s.extras, g.quest);
            o.U8(g.visited);
        }
    }
    o.U32(uint32_t(s.map.events.size()));
    for (const map::TimedEvent& e : s.map.events) TimedEvent(o, e);
    o.U32(uint32_t(m.townEvents.size()));
    for (const map::TownEvent& e : m.townEvents) {
        TimedEvent(o, e.event);
        o.U8(e.town);
        o.Bytes(&e.buildings, 8);
        o.Bytes(e.creatures, 0xe);
    }
}

void Points(Out& o, const std::vector<uint32_t>& v) {
    o.U16(uint32_t(v.size()));
    for (uint32_t x : v) o.U32(x);
}

void Records(Out& o, const SaveGameState& s) {
    o.U32(uint32_t(s.records.size()));
    for (const EventRecord& e : s.records) {
        const uint8_t* q = e.raw.data();
        o.U8(e.type);
        switch (e.type) {
        case kRecordMoveHero:
        case kRecordTeleport:
            o.U8(q[4]);
            o.U32(uint32_t(e.hero));
            o.U8(q[0x11]);
            o.Bytes(q + 0x0c, 4);
            o.Bytes(q + 0x12, 4);
            break;
        case kRecordClaimMine:
        case kRecordClaimTown:
            o.U8(q[4]);
            o.Bytes(q + 8, 4);
            o.U8(q[0x0d]);
            o.U8(q[0x0c]);
            break;
        case kRecordHideBoat:
        case kRecordShowBoat: {
            o.U8(q[4]);
            o.U8(e.boat);
            const int32_t v = o.v;
            if (v >= 0x12 && v != 0x1c && (v <= 0x1e || v >= 0x23)) {
                o.U8(q[0x0d]);
                o.U8(q[0x0c]);
                o.Bytes(q + 0x14, 2);
                o.Bytes(q + 0x10, 2);
            }
            if (e.type == kRecordShowBoat) {
                o.Bytes(q + 0x18, 4);
                o.Bytes(q + 0x1c, 4);
            }
            break;
        }
        case kRecordErase:
            o.U8(q[4]);
            o.Bytes(q + 8, 0x10);
            break;
        case kRecordHideHero:
        case kRecordShowHero:
            o.U8(q[4]);
            o.U32(uint32_t(e.hero));
            o.U8(q[0x0c]);
            o.U8(uint32_t(q[0x0d] | q[0x0e] << 6));
            if (e.type == kRecordShowHero) {
                o.Bytes(q + 0x10, 4);
                o.Bytes(q + 0x14, 4);
                o.U8(q[0x18]);
                o.U8(q[0x19]);
            }
            break;
        case kRecordPlayerDeath:
            o.U8(q[4]);
            o.U8(q[8]);
            break;
        case kRecordShroud:
            o.U8(e.shroud.player);
            o.U16(uint32_t(e.shroud.entries.size()));
            for (const map::ShroudEntry& x : e.shroud.entries) {
                o.U16(x.x);
                o.U16(x.yz);
                o.U16(x.before);
                o.U16(x.after);
            }
            break;
        default: break;
        }
    }
}

}  // namespace

LegacyCampaignHack& LegacyHack() {
    static LegacyCampaignHack h;
    return h;
}

// The fixed legacy campaign record (SCampaign::load below version 28, 0x66a9 bytes) made from the campaign block: the
// campaign number taken modulo 7 and at most 4 scenarios (the scenario index table holds 7 x 4), the crossover pools'
// first 8 heroes in the old 0x462-byte layout (their first 18 worn artifacts; the 19th slot the loader reads is the
// first backpack entry), the assigned heroes as bytes; the other old fields zero. LegacyHack() changes the next ones.
std::vector<uint8_t> LegacyCampaignRecord(const CampaignInfo& c) {
    const LegacyCampaignHack& hack = LegacyHack();
    std::vector<uint8_t> b(0x66a9, 0);
    auto put32 = [&](size_t at, int32_t v) { std::memcpy(&b[at], &v, 4); };
    auto put16 = [&](size_t at, int32_t v) {
        const int16_t w = int16_t(v);
        std::memcpy(&b[at], &w, 2);
    };
    const int32_t campaign = hack.rawCampaignSet ? hack.rawCampaign : ((c.bigCampaignIndex % 7) + 7) % 7;
    b[0] = c.mapIndex;
    b[1] = uint8_t(campaign);
    b[2] = c.cheater;
    b[3] = c.avgScoreAbove350;
    const size_t n = hack.scenarios >= 0 ? size_t(hack.scenarios) : std::min<size_t>(c.scenarios.size(), 4);
    put32(5, int32_t(n));
    const std::string name = c.text.substr(0, 60);
    std::memcpy(&b[9], name.c_str(), name.size());
    for (size_t i = 0; i < n && i < c.scenarios.size(); ++i) {
        const int64_t at = int64_t(campaign) * 32 + int64_t(i);
        if (at < -0x6e || 0x36e + 2 * at + 2 > int64_t(b.size())) continue;  // (the reader refuses those)
        b[size_t(0x6e + at)] = c.scenarios[i].b00;
        put16(size_t(0x16e + 2 * at), c.scenarios[i].i04);
        put16(size_t(0x36e + 2 * at), c.scenarios[i].i08);
    }
    std::memcpy(&b[0x56e], c.b24.data(), 8);
    put32(0x576, c.i10);
    for (size_t pool = 0; pool < 2 && pool < c.crossover.size(); ++pool) {
        const std::vector<game::HeroState>& heroes = c.crossover[pool].heroes;
        const size_t count = std::min<size_t>(heroes.size(), 8);
        b[0x669f + pool] = uint8_t(count);
        for (size_t k = 0; k < count; ++k) {
            const game::HeroState& h = heroes[k];
            const size_t o = 0x207f + 0x462 * (pool * 8 + k);
            put16(o + 0x18, h.spellPoints);
            put32(o + 0x1a, h.id);
            b[o + 0x1e] = uint8_t(h.owner);
            std::memcpy(&b[o + 0x1f], h.name, 13);
            b[o + 0x1f + 12] = 0;
            put32(o + 0x2c, h.heroClass);
            b[o + 0x30] = h.picture;
            put16(o + 0x3b, h.unk3f);
            put32(o + 0x4d, h.experience);
            put16(o + 0x51, h.level);
            b[o + 0x8b] = h.levelSeed;
            b[o + 0x8c] = h.unk90;
            for (int i = 0; i < 7; ++i) {
                put32(o + 0x8d + 4 * size_t(i), h.armyTypes[i]);
                put32(o + 0xa9 + 4 * size_t(i), h.armyCounts[i]);
            }
            std::memcpy(&b[o + 0xc5], h.secSkill, 28);
            std::memcpy(&b[o + 0xe1], h.secSkillPosition, 28);
            put32(o + 0xfd, h.secSkillCount);
            for (int slot = 0; slot < 18; ++slot) {
                put32(o + 0x129 + 8 * size_t(slot), h.bodyArtifacts[slot].id);
                put32(o + 0x12d + 8 * size_t(slot), h.bodyArtifacts[slot].extra);
            }
            for (int i = 0; i < 64; ++i) {
                put32(o + 0x1b9 + 8 * size_t(i), h.backpack[i].id);
                put32(o + 0x1bd + 8 * size_t(i), h.backpack[i].extra);
            }
            b[o + 0x3b9] = h.backpackCount;
            std::memcpy(&b[o + 0x3ba], h.learnedSpells, 70);
            std::memcpy(&b[o + 0x400], h.availableSpells, 70);
            std::memcpy(&b[o + 0x446], h.primarySkill, 4);
        }
    }
    for (size_t i = 0; i < 8 && i < c.i6c.size(); ++i) b[0x66a1 + i] = uint8_t(c.i6c[i]);
    if (hack.scrollSet && b[0x669f] > 0) {  // SP-24: misc slot 1 (9) of the first pool's first hero
        constexpr size_t kMisc1 = 0x207f + 0x129 + 8 * 9;
        constexpr int32_t kSpellScroll = 1;
        const auto put = [&](size_t at, int32_t v) { for (int i = 0; i < 4; ++i) b[at + size_t(i)] = uint8_t(uint32_t(v) >> (8 * i)); };
        put(kMisc1, kSpellScroll);
        put(kMisc1 + 4, hack.scrollSpell);
    }
    if (hack.longName > 0 && b[0x669f] > 0) {  // the first pool's first hero: letters, then a NUL
        const size_t o = 0x207f + 0x1f;
        for (int32_t k = 0; k < hack.longName && o + size_t(k) + 1 < b.size(); ++k) b[o + size_t(k)] = uint8_t('a' + k % 26);
        if (o + size_t(hack.longName) < b.size()) b[o + size_t(hack.longName)] = 0;
    }
    return b;
}

std::vector<uint8_t> WriteLegacySave(const SaveGameState& s, int32_t version) {
    Out o(version);
    // SavedGameHeader.
    o.Bytes(s.campaign ? "H3SVC\0\0" : "H3SVG\0\0", 8);
    o.U32(uint32_t(version));
    if (version >= 40) o.U32(uint32_t(s.mapKind));
    o.Bytes(s.headerStack.data(), 0x20);
    MapHeader(o, s.mapInfo);
    SetupOptions(o, s.setupOptions);
    o.U16(s.campaign);
    if (s.campaign && version < 28) {
        const std::vector<uint8_t> rec = LegacyCampaignRecord(s.campaignInfo);
        o.Bytes(rec.data(), rec.size());
    } else if (s.campaign) {
        const CampaignInfo& c = s.campaignInfo;
        o.U8(c.cheater);
        if (version >= 26) o.U8(c.avgScoreAbove350);
        o.U8(c.mapIndex);
        o.U8(uint32_t(c.bigCampaignIndex));
        o.U8(uint32_t(c.i08));
        o.U8(c.crossoverArrayIndex);
        o.U8(uint32_t(c.i10));
        o.Str32(c.text);
        o.Bytes(c.b24.data(), version >= 36 ? 0x15 : 14);
        o.U8(uint32_t(c.scenarios.size()));
        for (const CampaignScenario& e : c.scenarios) {
            o.U8(e.b00);
            o.U32(uint32_t(e.i04));
            o.U32(uint32_t(e.i08));
            o.U8(e.b10);
            o.U8(e.b0c);
        }
        o.U8(uint32_t(c.crossover.size()));
        for (const CrossoverGroup& g : c.crossover) {
            o.U8(uint32_t(g.heroes.size()));
            for (const game::HeroState& h : g.heroes) Hero(o, h);
            o.U16(uint32_t(g.artifacts.size()));
            for (const game::HeroArtifact& a : g.artifacts) {
                o.U16(uint32_t(a.id));
                o.U16(uint32_t(a.extra));
            }
        }
        o.U8(uint32_t(c.i6c.size()));
        for (int32_t v : c.i6c) o.U16(uint32_t(v));
    }
    // strcpy of the name over the buffer's stack bytes (the state keeps them).
    std::array<uint8_t, 0x15f> name = s.nameBuffer;
    std::memcpy(name.data(), s.saveName.c_str(), s.saveName.size() < 0x15e ? s.saveName.size() + 1 : 0x15e);
    o.Bytes(name.data(), 0x15f);
    o.U16(uint32_t(s.f1f454));
    o.U8(uint32_t(s.f1f635));
    o.Bytes(s.isDead.data(), 8);
    for (const PlayerRecord& p : s.players) o.U32(p.raw[0xe2]);
    o.U32(uint32_t(s.currentPlayer));
    // game::load.
    if (version >= 41) o.U8(s.g69955c);
    if (version >= 34) {
        o.Bytes(s.scenario.artifactBanned.data(), 0x90);
        o.Bytes(s.randomArtifacts.data(), 0x90);
    } else if (version >= 25) {
        o.Bytes(s.scenario.artifactBanned.data(), 0x81);
        o.Bytes(s.randomArtifacts.data(), 0x81);
    }
    if (version >= 29) o.Bytes(s.scenario.bannedSkills.data(), 0x1c);
    o.Str16(s.rumour.text);
    o.Bytes(s.rumour.cannedUsed.data(), 0x100);
    o.U32(uint32_t(s.scenario.rumors.size()));
    for (const map::Rumor& e : s.scenario.rumors) {
        o.Str16(e.text);
        o.U8(e.used);
    }
    o.U8(uint32_t(s.blackMarkets.size()));
    for (const auto& e : s.blackMarkets) o.Bytes(e.data(), 0x1c);
    FullMap(o, s);
    const map::MapObjects& m = s.map.objects;
    o.U8(uint32_t(m.signs.size()));
    for (const map::Sign& e : m.signs) {
        o.Str16(e.message);
        o.U8(e.hasMessage);
    }
    o.U8(uint32_t(m.mines.size()));
    for (const map::Mine& e : m.mines) {
        o.U8(e.owner);
        o.U8(e.type);
        o.U8(e.abandoned);
        if (version >= 25) {
            o.Army(e.guards);
        } else {
            // One signed byte pair: the first stack, its count cut to the byte.
            o.U8(uint32_t(e.guards.types[0]));
            o.U8(uint32_t(e.guards.counts[0]));
        }
        o.U8(e.x);
        o.U8(e.y);
        o.U8(e.z);
    }
    o.U16(uint32_t(m.dwellings.size()));
    for (const map::Dwelling& d : m.dwellings) {
        o.U8(d.owner);
        o.U8(d.type);
        o.U8(d.subtype);
        for (int32_t c : d.creatures) o.U8(uint32_t(c));
        o.Bytes(d.counts, 8);
        o.U8(d.x);
        o.U8(d.y);
        o.U8(d.z);
        o.Army(d.guards);
        o.U8(d.unknown58);
    }
    o.U8(uint32_t(m.garrisons.size()));
    for (const map::Garrison& e : m.garrisons) {
        o.U8(e.owner);
        o.Army(e.army);
        o.U8(e.x);
        o.U8(e.y);
        o.U8(e.z);
        if (version >= 28) o.U8(e.removable);
    }
    o.U8(uint32_t(m.boats.size()));
    for (size_t i = 0; i < m.boats.size(); ++i) {
        const map::Boat& b = m.boats[i];
        for (uint32_t v : {uint32_t(b.active), uint32_t(b.index), uint32_t(b.subtype), uint32_t(b.unknown1b),
                           uint32_t(b.owner)})
            o.U8(v);
        o.U16(uint32_t(b.hero));
        o.U8(b.unknown24);
        o.U16(b.x);
        o.U16(b.y);
        o.U16(b.z);
        o.U8(b.obscuring);
        const uint32_t bits = i < s.extras.boatPositionBits.size() ? s.extras.boatPositionBits[i] : 0;
        o.U32(uint32_t(b.px) | uint32_t(b.py) << 16 | uint32_t(b.pz) << 26 | bits);
        o.U32(uint32_t(b.cellObjectType));
        o.U8(b.cellEntrance);
        o.U32(b.cellSetup);
    }
    o.U8(s.obeliskCount);
    o.Bytes(s.obeliskVisited.data(), 0x30);
    for (const PlayerRecord& p : s.players) Player(o, p);
    o.U8(uint32_t(s.towns.size()));
    for (const game::TownState& t : s.towns) Town(o, t);
    const size_t heroes = version < 25 ? 128 : size_t(game::kHeroCount);
    for (size_t i = 0; i < heroes && i < s.heroes.size(); ++i) Hero(o, s.heroes[i]);
    if (version < 31) o.Zeros(8);
    o.Bytes(s.scenario.heroOwner.data(), version >= 25 ? 0x9c : 0x80);
    if (version >= 31)
        for (int32_t e : s.scenario.heroMayBeHiredBy) o.U8(uint32_t(e));
    o.U8(s.f1f4d4);
    o.U8(s.f1f634);
    o.U16(uint32_t(s.grail.x));
    o.U16(uint32_t(s.grail.y));
    o.U8(s.grail.z);
    o.U8(s.grail.radius);
    o.U8(s.grail.present);
    o.U8(uint32_t(s.mapKind));
    o.U8(s.cheater);
    o.U16(s.date.day);
    o.U16(s.date.week);
    o.U16(s.date.month);
    o.Bytes(s.f1f644.data(), 0x20);
    o.Bytes(s.artifactMerchant.data(), 0x1c);
    o.Bytes(s.visited.data(), 0x20);
    o.Bytes(s.keymasters.data(), 8);
    o.Bytes(s.cartographers.data(), 6);
    o.Bytes(s.f4e372.data(), 3);
    o.U32(0);
    o.Bytes(s.map.body.tileVision.data(), s.map.body.tileVision.size());
    const size_t pools = version >= 32 ? 8 : 3;
    for (size_t i = 0; i < pools; ++i) Points(o, s.monolithsTwoWay[i]);
    for (size_t i = 0; i < pools; ++i) Points(o, s.monolithsOneWay[i]);
    Points(o, s.whirlpools);
    Points(o, s.gates.positions);
    Points(o, std::vector<uint32_t>(s.gates.exits.begin(), s.gates.exits.end()));
    o.U16(uint32_t(s.universities.size()));
    for (const auto& e : s.universities) o.Bytes(e.data(), 0x10);
    o.U16(uint32_t(s.creatureBanks.size()));
    for (const CreatureBank& b : s.creatureBanks) {
        o.Bytes(b.raw.data(), 0x59);
        Points(o, std::vector<uint32_t>(b.list.begin(), b.list.end()));
    }
    Records(o, s);
    return o.data;
}

}  // namespace savetest

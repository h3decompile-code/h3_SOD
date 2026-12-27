// NewfullMap::save and its parts (see save_game.h).
#include <cstring>

#include "h3/save/save_game.h"
#include "h3/save/save_ids.h"
#include "h3/save/save_io.h"
#include "h3/save/save_records.h"

namespace h3::save {

using namespace io;

namespace {

// Passes kNotReproduced through, maps any other negative result to −1.
int Fail(int r) { return r == kNotReproduced ? r : -1; }

const char* Cstr(const std::string& s) { return s.c_str(); }

// NewfullMap::saveMapLayer(file, size, level): size² cells from cell size(+0xd4)²·level on, row by row. Each cell:
// terrain, terrain sprite, river, river sprite, road, road sprite (bytes), flags, object type (low word), subtype,
// drawn object (words), the data (dword), the drawing list's count (dword) and its entries (4 bytes each). size² or
// −1 (every write is checked).
int SaveMapLayer(SaveFile& f, const map::MapBody& b, int32_t size, int32_t level) {
    const int64_t base = int64_t(b.size) * b.size * level;
    if (size > 0) {
        for (int64_t k = 0; k < int64_t(size) * size; ++k) {
            const int64_t at = base + k;
            if (at < 0 || at >= int64_t(b.cells.size())) return kNotReproduced;
            const map::MapCell& c = b.cells[size_t(at)];
            for (uint8_t v : {c.terrain, c.terrainSprite, c.river, c.riverSprite, c.road, c.roadSprite})
                if (Short(Byte(f, v), 1)) return -1;
            if (Short(Word(f, c.flags), 2)) return -1;
            if (Short(Word(f, uint16_t(c.objectType)), 2)) return -1;
            if (Short(Word(f, uint16_t(c.objectSubtype)), 2)) return -1;
            if (Short(Word(f, c.drawnObject), 2)) return -1;
            if (Short(Dword(f, c.setup), 4)) return -1;
            if (Short(Dword(f, uint32_t(c.draws.size())), 4)) return -1;
            for (const map::ObjectDraw& d : c.draws) {
                const uint8_t e[4] = {uint8_t(d.object), uint8_t(d.object >> 8), d.tile, d.layer};
                if (Short(f.Write(e, 4), 4)) return -1;
            }
        }
    }
    return size * size;
}

// A bitset<48> mask: the 6 low bytes.
int32_t Mask48(SaveFile& f, uint64_t m) {
    uint8_t b[6];
    for (int i = 0; i < 6; ++i) b[i] = uint8_t(m >> (8 * i));
    return f.Write(b, 6);
}

// NewfullMap::saveObjectType: 1 or −1 (the name's result is not checked).
int SaveObjectType(SaveFile& f, const map::ObjectTemplate& t) {
    if (WriteString16(f, t.defName) == kNotReproduced) return kNotReproduced;
    if (Short(Byte(f, t.width), 1)) return -1;
    if (Short(Byte(f, t.height), 1)) return -1;
    if (Short(Mask48(f, t.colors), 6)) return -1;
    if (Short(Mask48(f, t.passability), 6)) return -1;
    if (Short(Mask48(f, t.shadow), 6)) return -1;
    if (Short(Mask48(f, t.entrances), 6)) return -1;
    if (Short(Word(f, uint16_t(t.type)), 2)) return -1;
    if (Short(Dword(f, uint32_t(t.subtype)), 4)) return -1;
    return Short(Byte(f, t.flat), 1) ? -1 : 1;
}

// NewfullMap::saveObject: x, y, z, the template index (the data and +0A are not saved). 0 or −1.
int SaveObject(SaveFile& f, const map::MapObject& o) {
    if (Short(Byte(f, o.x), 1)) return -1;
    if (Short(Byte(f, o.y), 1)) return -1;
    if (Short(Byte(f, o.z), 1)) return -1;
    return Short(Word(f, o.templateIndex), 2) ? -1 : 0;
}

// NewfullMap::saveMapObjects: 1 or −1.
int SaveMapObjects(SaveFile& f, const map::MapObjects& s) {
    if (Short(Dword(f, uint32_t(s.templates.size())), 4)) return -1;
    for (const map::ObjectTemplate& t : s.templates) {
        const int r = SaveObjectType(f, t);
        if (r < 0) return Fail(r);
    }
    if (Short(Dword(f, uint32_t(s.objects.size())), 4)) return -1;
    for (const map::MapObject& o : s.objects)
        if (SaveObject(f, o) < 0) return -1;
    return 1;
}

// NewfullMap::saveTreasureData: 0 or −1.
int SaveTreasure(SaveFile& f, const map::Treasure& t) {
    if (WriteString16(f, t.message) == kNotReproduced) return kNotReproduced;
    if (Short(Byte(f, t.hasGuards), 1)) return -1;
    if (t.hasGuards) SaveArmy(f, t.guards);
    return 0;
}

// NewfullMap::saveBlackBox: 0 or −1.
int SaveBlackBox(SaveFile& f, const map::BlackBox& b) {
    if (Short(Byte(f, b.hasTreasure), 1)) return -1;
    if (b.hasTreasure) {
        if (WriteString16(f, b.treasure.message) == kNotReproduced) return kNotReproduced;
        if (Short(Byte(f, b.treasure.hasGuards), 1)) return -1;
        if (b.treasure.hasGuards) SaveArmy(f, b.treasure.guards);
    }
    if (Short(Dword(f, uint32_t(b.experience)), 4)) return -1;
    if (Short(Dword(f, uint32_t(b.mana)), 4)) return -1;
    if (Short(Byte(f, uint8_t(b.morale)), 1)) return -1;
    if (Short(Byte(f, uint8_t(b.luck)), 1)) return -1;
    for (int32_t v : b.resources)
        if (Short(Dword(f, uint32_t(v)), 4)) return -1;
    for (uint8_t v : b.primary)
        if (Short(Byte(f, v), 1)) return -1;
    if (Short(Byte(f, uint8_t(b.skills.size())), 1)) return -1;
    for (const auto& s : b.skills) {
        if (Short(Byte(f, uint8_t(s.first)), 1)) return -1;
        if (Short(Byte(f, uint8_t(s.second)), 1)) return -1;
    }
    if (Short(Byte(f, uint8_t(b.artifacts.size())), 1)) return -1;
    for (int32_t a : b.artifacts)
        if (Short(Byte(f, uint8_t(a)), 1)) return -1;
    if (Short(Byte(f, uint8_t(b.spells.size())), 1)) return -1;
    for (int32_t s : b.spells)
        if (Short(Byte(f, uint8_t(s)), 1)) return -1;
    // Inlined here: armyGroup::getNumArmies GOG 0x44acc0 (H3Army::GetStackCount): the slots with a type other than −1; then the first n slots.
    int32_t n = 0;
    for (int32_t t : b.creatures.types) n += t != -1;
    if (Short(Byte(f, uint8_t(n)), 1)) return -1;
    for (int32_t k = 0; k < n; ++k) {
        Word(f, uint16_t(b.creatures.types[k]));
        if (Short(Word(f, uint16_t(b.creatures.counts[k])), 2)) return -1;
    }
    return 0;
}

// NewfullMap::saveMonsterData: 0 or −1.
int SaveMonsterData(SaveFile& f, const map::MonsterMessage& m) {
    if (WriteString16(f, m.message) == kNotReproduced) return kNotReproduced;
    for (int32_t v : m.resources)
        if (Short(Dword(f, uint32_t(v)), 4)) return -1;
    return Short(Byte(f, uint8_t(m.artifact)), 1) ? -1 : 0;
}

// type_quest::save GOG 0x56cf70 (the base part every class's save ends in): +0x04, +0x38, the deadline, and the
// proposal, progress and completion texts as dword length + bytes.
void SaveQuestBase(SaveFile& f, const map::Quest& q) {
    Byte(f, q.seerHut);
    Byte(f, uint8_t(q.textVariant));
    Dword(f, uint32_t(q.deadline));
    for (const std::string* s : {&q.proposal, &q.progress, &q.completion}) {
        Dword(f, uint32_t(s->size()));
        f.Write(Cstr(*s), int32_t(s->size()));
    }
}

// type_experience_quest::save GOG 0x56d630 (also type_be_hero_quest's: the same function): the value as a word.
void SaveExperienceQuest(SaveFile& f, const map::Quest& q) {
    Word(f, uint16_t(q.value));
    SaveQuestBase(f, q);
}

// type_skill_quest::save GOG 0x56dec0: the four primary skills.
void SaveSkillQuest(SaveFile& f, const map::Quest& q) {
    f.Write(q.primary.data(), game::kPrimarySkillCount);
    SaveQuestBase(f, q);
}

// type_defeat_hero_quest::save GOG 0x56e5f0: the hero (word, +0x44) and the players (byte, +0x48).
void SaveDefeatHeroQuest(SaveFile& f, const map::Quest& q, const QuestTail& t) {
    Word(f, uint16_t(t.f44));
    Byte(f, uint8_t(t.f48));
    SaveQuestBase(f, q);
}

// type_monster_quest::save GOG 0x56ee20: the position (dword), the monster (word), the killer (byte).
void SaveMonsterQuest(SaveFile& f, const map::Quest& q, const QuestTail& t) {
    Dword(f, t.f44);
    Word(f, t.f48);
    Byte(f, t.f4c);
    SaveQuestBase(f, q);
}

// type_artifact_quest::save GOG 0x5700a0: the count (byte), then the artifacts (words).
void SaveArtifactQuest(SaveFile& f, const map::Quest& q) {
    Byte(f, uint8_t(q.artifacts.size()));
    for (int32_t a : q.artifacts) Word(f, uint16_t(a));
    SaveQuestBase(f, q);
}

// type_creature_quest::save GOG 0x571280: the types' count (byte), then each type (word) and count (dword).
void SaveCreatureQuest(SaveFile& f, const map::Quest& q) {
    Byte(f, uint8_t(q.creatureTypes.size()));
    for (size_t i = 0; i < q.creatureTypes.size(); ++i) {
        Word(f, uint16_t(q.creatureTypes[i]));
        Dword(f, uint32_t(i < q.creatureCounts.size() ? q.creatureCounts[i] : 0));
    }
    SaveQuestBase(f, q);
}

// type_resource_quest::save GOG 0x571be0: the seven amounts.
void SaveResourceQuest(SaveFile& f, const map::Quest& q) {
    rec::WriteInts(f, q.resources);  // 0x1c bytes
    SaveQuestBase(f, q);
}

// type_belong_to_player_quest::save GOG 0x572860: the player (byte).
void SaveBelongToPlayerQuest(SaveFile& f, const map::Quest& q) {
    Byte(f, uint8_t(q.value));
    SaveQuestBase(f, q);
}

// The quests' save (vtable +0x34; void): the class's own fields, then type_quest::save's part.
void SaveQuest(SaveFile& f, const map::Quest& q, const QuestTail& t) {
    switch (q.type) {
    case quest_type::kExperience: case quest_type::kBeHero: SaveExperienceQuest(f, q); break;
    case quest_type::kPrimarySkills: SaveSkillQuest(f, q); break;
    case quest_type::kDefeatHero: SaveDefeatHeroQuest(f, q, t); break;
    case quest_type::kDefeatMonster: SaveMonsterQuest(f, q, t); break;
    case quest_type::kArtifacts: SaveArtifactQuest(f, q); break;
    case quest_type::kCreatures: SaveCreatureQuest(f, q); break;
    case quest_type::kResources: SaveResourceQuest(f, q); break;
    case quest_type::kBePlayer: SaveBelongToPlayerQuest(f, q); break;
    default: SaveQuestBase(f, q); break;
    }
}

// The quest pointer of a hut or guard: none (a 0 byte), or getType (vtable +0x20) and the quest's save.
// kNotReproduced: an index past the quests.
int SaveQuestOf(SaveFile& f, int32_t quest, const map::MapObjects& s, const SaveExtras& x) {
    if (quest < 0) {
        Byte(f, 0);
        return 0;
    }
    if (size_t(quest) >= s.quests.size()) return kNotReproduced;
    const map::Quest& q = s.quests[size_t(quest)];
    if (q.type == quest_type::kCreatures && q.creatureCounts.size() < q.creatureTypes.size()) return kNotReproduced;  // reads past +0x40
    Byte(f, uint8_t(map::QuestType(q)));
    SaveQuest(f, q, size_t(quest) < x.questTails.size() ? x.questTails[size_t(quest)] : DefaultQuestTail(q.type));
    return 0;
}

// TTimedEvent::Save: 0 or −1.
template <class E>
int SaveTimedEvent(SaveFile& f, const E& e) {
    const int r = WriteString16(f, e.text);
    if (r < 0) return Fail(r);
    if (Short(rec::WriteInts(f, e.resources), 0x1c)) return -1;
    if (Short(Byte(f, e.players), 1)) return -1;
    Byte(f, e.humans);
    if (Short(Byte(f, e.computers), 1)) return -1;
    if (Short(Word(f, e.firstDay), 2)) return -1;
    return Short(Word(f, e.period), 2) ? -1 : 0;
}

}  // namespace

int SaveFullMap(SaveFile& f, const map::FullMap& m, const SaveExtras& x, int32_t size, uint8_t underground) {
    // ENG 0x4fe590 (0x4fe2b0).
    int r = SaveMapLayer(f, m.body, size, 0);
    if (r < 0) return Fail(r);
    if (underground != 0) {
        r = SaveMapLayer(f, m.body, size, 1);
        if (r < 0) return Fail(r);
    }
    const map::MapObjects& s = m.objects;
    r = SaveMapObjects(f, s);
    if (r < 0) return Fail(r);
    if (Short(Dword(f, uint32_t(s.blackBoxes.size()), 2), 2)) return -1;
    for (const map::BlackBox& b : s.blackBoxes) {
        r = SaveBlackBox(f, b);
        if (r < 0) return Fail(r);
    }
    if (Short(Dword(f, uint32_t(s.treasures.size()), 2), 2)) return -1;
    for (const map::Treasure& t : s.treasures) {
        r = SaveTreasure(f, t);
        if (r < 0) return Fail(r);
    }
    if (Short(Dword(f, uint32_t(s.monsterMessages.size()), 2), 2)) return -1;
    for (const map::MonsterMessage& e : s.monsterMessages) {
        r = SaveMonsterData(f, e);
        if (r < 0) return Fail(r);
    }
    if (Short(Dword(f, uint32_t(s.seerHuts.size()), 2), 2)) return -1;
    for (size_t i = 0; i < s.seerHuts.size(); ++i) {  // TSeerHut::save; the result is not checked
        const map::SeerHut& h = s.seerHuts[i];
        if (SaveQuestOf(f, h.quest, s, x) == kNotReproduced) return kNotReproduced;
        uint8_t reward[rec::kSeerHutRewardSize];
        rec::EncodeSeerHutReward(h, reward);
        f.Write(reward, 0xc);
        Byte(f, i < x.seerHutByte12.size() ? x.seerHutByte12[i] : 0);
        Byte(f, h.visited);
        Byte(f, h.name);
    }
    Dword(f, uint32_t(s.questGuards.size()), 2);  // not checked
    for (const map::QuestGuard& g : s.questGuards) {  // TQuestGuard::save
        if (SaveQuestOf(f, g.quest, s, x) == kNotReproduced) return kNotReproduced;
        Byte(f, g.visited);
    }
    // saveTimedEventList.
    if (Short(Dword(f, uint32_t(m.events.size())), 4)) return -1;
    for (const map::TimedEvent& e : m.events) {
        r = SaveTimedEvent(f, e);
        if (r < 0) return Fail(r);
    }
    // saveTownEventList: the event's own result is not checked.
    if (Short(Dword(f, uint32_t(s.townEvents.size())), 4)) return -1;
    for (const map::TownEvent& e : s.townEvents) {
        if (SaveTimedEvent(f, e.event) == kNotReproduced) return kNotReproduced;
        if (Short(Byte(f, e.town), 1)) return -1;
        if (Short(rec::WriteInts(f, &e.buildings, 1), 8)) return -1;
        if (Short(rec::WriteInts(f, e.creatures), 0xe)) return -1;
    }
    return 0;
}

}  // namespace h3::save

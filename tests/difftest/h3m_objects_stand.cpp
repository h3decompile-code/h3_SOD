#include "difftest/h3m_objects_stand.h"

#include <cstdio>
#include <cstring>

#include "h3/game/town_data.h"
#include "h3/map/h3m_towns.h"
#include "test.h"
#include "difftest/leak_trace.h"
#include "difftest/throw_catch.h"

namespace h3mtest {

namespace {

// A bitset<70> of the image (3 dwords, bits 70..95 zero) against ours.
bool SameSpells(const std::bitset<70>& b, const uint8_t* e) {
    for (size_t i = 0; i < 96; ++i)
        if (((e[i >> 3] >> (i & 7)) & 1) != (i < 70 && b[i] ? 1 : 0)) return false;
    return true;
}

// The six file bytes of a bitset<48> (bytes 6..7 of the image's 8 are uninitialized in a town setup).
bool Same48(uint64_t v, const uint8_t* e) { return (U64At(e) & 0xFFFFFFFFFFFFull) == v; }

std::string CompareTowns(const MapObjects& s, const Lists& L) {
    {
        const ImageVec v = L.Game(L.townSetups);
        if (v.count - L.townSetups.before != s.townSetups.size()) return "town setup count";
        for (size_t i = 0; i < s.townSetups.size(); ++i) {
            const uint8_t* e = v.At(L.townSetups.before + i, 0x88);
            const TownSetup& t = s.townSetups[i];
            const bool same =
                U32At(e) == t.id && e[4] == t.owner && e[5] == t.customBuildings &&
                (t.customBuildings ? Same48(t.built, e + 8) && Same48(t.disabled, e + 0x10) : e[0x18] == t.fort) &&
                e[0x19] == t.customGarrison && SameArmy(t.garrison, e + 0x1C) && e[0x54] == t.customName &&
                VcStr(e + 0x58) == t.name && I32At(e + 0x68) == t.type && e[0x6C] == t.formation &&
                SameSpells(t.possibleSpells, e + 0x70) && SameSpells(t.forcedSpells, e + 0x7C);
            if (!same) return "town setup " + std::to_string(i);
        }
    }
    const ImageVec v = L.Map(L.townEvents);
    if (v.count - L.townEvents.before != s.townEvents.size()) return "town event count";
    for (size_t i = 0; i < s.townEvents.size(); ++i) {
        const uint8_t* e = v.At(L.townEvents.before + i, 0x50);
        const TownEvent& t = s.townEvents[i];
        bool same = VcStr(e) == t.event.text && e[0x2C] == t.event.players && e[0x2D] == t.event.humans &&
                    e[0x2E] == t.event.computers && uint16_t(e[0x30] | e[0x31] << 8) == t.event.firstDay &&
                    uint16_t(e[0x32] | e[0x33] << 8) == t.event.period && e[0x34] == t.town && U64At(e + 0x38) == t.buildings;
        for (int k = 0; k < 7; ++k)
            same = same && I32At(e + 0x10 + 4 * k) == t.event.resources[k] &&
                   uint16_t(e[0x40 + 2 * k] | e[0x41 + 2 * k] << 8) == t.creatures[k];
        if (!same) return "town event " + std::to_string(i);
    }
    return {};
}

bool SameInts(const ImageVec& v, const std::vector<int32_t>& ours) {
    if (v.count != ours.size()) return false;
    for (size_t k = 0; k < ours.size(); ++k)
        if (I32At(v.At(k, 4)) != ours[k]) return false;
    return true;
}

// The image's quest object e against ours: the class (vtable and its getType) and every field the constructor and the
// readers write ("" if they match). targets: setDefaultText has run (game::newMap), so +0x44/+0x48 of types 3 and 4
// hold what it found (a found monster's position without its stack bits).
std::string QuestDiff(const Quest& q, const uint8_t* e, bool targets) {
    if (q.type < 1 || q.type > 9 || U32At(e) != uint32_t(o::kQuestVtables) + 0x3Cu * uint32_t(q.type - 1)) return "class";
    if (ref::CallThis<int>(U32At(Ptr(e) + 0x20), static_cast<const void*>(e)) != q.type) return "getType";
    if (e[4] != q.seerHut) return "seer hut flag";
    const std::string* ours[3] = {&q.proposal, &q.progress, &q.completion};
    for (int k = 0; k < 3; ++k) {
        const std::string theirs = VcStr(e + 0x08 + 0x10 * k);
        if (theirs != *ours[k]) {
            size_t at = 0;
            while (at < theirs.size() && at < ours[k]->size() && theirs[at] == (*ours[k])[at]) ++at;
            return "text " + std::to_string(k) + " (length " + std::to_string(theirs.size()) + " vs " +
                   std::to_string(ours[k]->size()) + ", first difference at " + std::to_string(at) + ")";
        }
    }
    if (I32At(e + 0x38) != q.textVariant) return "text variant";
    if (I32At(e + 0x3C) != q.deadline) return "deadline";
    bool same = true;
    switch (q.type) {
    case 1: case 8: case 9: same = U32At(e + 0x40) == q.value; break;
    case 2: same = std::memcmp(e + 0x40, q.primary.data(), 4) == 0; break;
    case 3:
        same = U32At(e + 0x40) == q.value && U32At(e + 0x44) == (targets ? q.target : ~0u) &&
               U32At(e + 0x48) == q.defeatedBy;
        break;
    case 4:  // +0x44: only bits 0..9 are set by the constructor, the rest is heap garbage
        if (targets) {
            const uint32_t mask = (q.target & 0x200) == 0 ? 0x3fff03ffu : ~0u;  // found (x >= 0): its stack bits apart
            same = U32At(e + 0x40) == q.value && ((U32At(e + 0x44) ^ q.target) & mask) == 0 &&
                   I32At(e + 0x48) == q.monster && I32At(e + 0x4C) == q.killer;
        } else {
            same = U32At(e + 0x40) == q.value && (U32At(e + 0x44) & 0x3FF) == 0x3FF && I32At(e + 0x48) == -1 &&
                   I32At(e + 0x4C) == q.killer;
        }
        break;
    case 5: same = SameInts(Vec(e + 0x40, 4), q.artifacts); break;
    case 6: same = SameInts(Vec(e + 0x40, 4), q.creatureCounts) && SameInts(Vec(e + 0x50, 4), q.creatureTypes); break;
    case 7:
        for (int k = 0; k < 7; ++k) same = same && I32At(e + 0x40 + 4 * k) == q.resources[size_t(k)];
        break;
    default: break;
    }
    return same ? std::string() : "data";
}

// The bits of the seer hut's +0x09 and +0x0D that TSeerHut::read writes for a reward type (the rest is stack garbage).
void RewardMasks(int32_t type, uint32_t& m1, uint32_t& m2) {
    m1 = m2 = 0;
    switch (type) {
    case 1: case 2: case 8: case 9: m1 = ~0u; break;
    case 3: case 4: m1 = 0xFF; break;
    case 5: case 7: m1 = m2 = ~0u; break;
    case 6: m1 = ~0u; m2 = 0xFF; break;
    case 10: m1 = ~0u; m2 = 0xFFFF; break;
    default: break;
    }
}

std::string Hex(size_t v) {
    char b[16];
    std::snprintf(b, sizeof b, "%zx", v);
    return b;
}

}  // namespace

ImageVec Vec(const uint8_t* v, size_t elem) {
    const uint8_t* b = Ptr(v + 4);
    const uint8_t* e = Ptr(v + 8);
    return {b, b ? size_t(e - b) / elem : 0};
}

bool SameArmy(const Army& a, const uint8_t* e) {
    for (int k = 0; k < 7; ++k)
        if (I32At(e + 4 * k) != a.types[k] || I32At(e + 0x1C + 4 * k) != a.counts[k]) return false;
    return true;
}

std::string CompareLists(const MapObjects& s, const Lists& L, const uint8_t* cobj, bool afterNewMap) {
    auto index = [&](const uint8_t* e) { return uint32_t((uintptr_t(Ptr(e)) - uintptr_t(cobj)) / 12); };
    {
        const ImageVec v = L.Map(L.treasures);
        if (v.count - L.treasures.before != s.treasures.size()) return "treasure count";
        for (size_t i = 0; i < s.treasures.size(); ++i) {
            const uint8_t* e = v.At(L.treasures.before + i, 0x4C);
            const Treasure& t = s.treasures[i];
            if (VcStr(e) != t.message || e[0x10] != t.hasGuards || !SameArmy(t.guards, e + 0x14)) return "treasure " + std::to_string(i);
        }
    }
    {
        const ImageVec v = L.Map(L.monsterMessages);
        if (v.count - L.monsterMessages.before != s.monsterMessages.size()) return "monster message count";
        for (size_t i = 0; i < s.monsterMessages.size(); ++i) {
            const uint8_t* e = v.At(L.monsterMessages.before + i, 0x30);
            const MonsterMessage& m = s.monsterMessages[i];
            bool same = VcStr(e) == m.message && I32At(e + 0x2C) == m.artifact;
            for (int k = 0; k < 7; ++k) same = same && I32At(e + 0x10 + 4 * k) == m.resources[k];
            if (!same) return "monster message " + std::to_string(i);
        }
    }
    {
        const ImageVec v = L.Map(L.blackBoxes);
        if (v.count - L.blackBoxes.before != s.blackBoxes.size()) return "black box count";
        for (size_t i = 0; i < s.blackBoxes.size(); ++i) {
            const uint8_t* e = v.At(L.blackBoxes.before + i, 0xE4);
            const BlackBox& b = s.blackBoxes[i];
            bool same = VcStr(e) == b.treasure.message && e[0x10] == b.treasure.hasGuards && SameArmy(b.treasure.guards, e + 0x14) &&
                        e[0x4C] == b.hasTreasure && I32At(e + 0x50) == b.experience && I32At(e + 0x54) == b.mana &&
                        int8_t(e[0x58]) == b.morale && int8_t(e[0x59]) == b.luck && std::memcmp(e + 0x78, b.primary, 4) == 0 &&
                        SameArmy(b.creatures, e + 0xAC);
            for (int k = 0; k < 7; ++k) same = same && I32At(e + 0x5C + 4 * k) == b.resources[k];
            const ImageVec sk = Vec(e + 0x7C, 8), ar = Vec(e + 0x8C, 4), sp = Vec(e + 0x9C, 4);
            same = same && sk.count == b.skills.size() && ar.count == b.artifacts.size() && sp.count == b.spells.size();
            for (size_t k = 0; same && k < b.skills.size(); ++k)
                same = I32At(sk.At(k, 8)) == b.skills[k].first && I32At(sk.At(k, 8) + 4) == b.skills[k].second;
            for (size_t k = 0; same && k < b.artifacts.size(); ++k) same = I32At(ar.At(k, 4)) == b.artifacts[k];
            for (size_t k = 0; same && k < b.spells.size(); ++k) same = I32At(sp.At(k, 4)) == b.spells[k];
            if (!same) return "black box " + std::to_string(i);
        }
    }
    {
        const ImageVec v = L.Map(L.placeholders);
        if (v.count - L.placeholders.before != s.placeholders.size()) return "placeholder count";
        for (size_t i = 0; i < s.placeholders.size(); ++i) {
            const uint8_t* e = v.At(L.placeholders.before + i, 0x10);
            const HeroPlaceholder& p = s.placeholders[i];
            if (index(e) != p.object || e[4] != p.owner || I32At(e + 8) != p.hero || (p.hero == -1 && e[0xC] != p.power))
                return "placeholder " + std::to_string(i);
        }
    }
    {
        const ImageVec v = L.Map(L.randomDwellings);
        if (v.count - L.randomDwellings.before != s.randomDwellings.size()) return "random dwelling count";
        for (size_t i = 0; i < s.randomDwellings.size(); ++i) {
            const uint8_t* e = v.At(L.randomDwellings.before + i, 0x10);
            const RandomDwelling& d = s.randomDwellings[i];
            const uint16_t factions = uint16_t(e[4] | e[5] << 8);
            if (I32At(e) != d.town || (d.town == 0 && factions != d.factions) || e[6] != d.owner || e[7] != d.minLevel ||
                e[8] != d.maxLevel || index(e + 0xC) != d.object)
                return "random dwelling " + std::to_string(i);
        }
    }
    {
        const ImageVec v = L.Game(L.signs);
        if (v.count - L.signs.before != s.signs.size()) return "sign count";
        for (size_t i = 0; i < s.signs.size(); ++i) {
            const uint8_t* e = v.At(L.signs.before + i, 0x14);
            if (e[0] != s.signs[i].hasMessage || VcStr(e + 4) != s.signs[i].message) return "sign " + std::to_string(i);
        }
    }
    {
        const ImageVec v = L.Game(L.mines);
        if (v.count - L.mines.before != s.mines.size()) return "mine count";
        for (size_t i = 0; i < s.mines.size(); ++i) {
            const uint8_t* e = v.At(L.mines.before + i, 0x40);
            const Mine& m = s.mines[i];
            if (e[0] != m.owner || e[1] != m.type || e[2] != m.abandoned || !SameArmy(m.guards, e + 4) || e[0x3C] != m.x ||
                e[0x3D] != m.y || e[0x3E] != m.z)
                return "mine " + std::to_string(i);
        }
    }
    {
        const ImageVec v = L.Game(L.garrisons);
        if (v.count - L.garrisons.before != s.garrisons.size()) return "garrison count";
        for (size_t i = 0; i < s.garrisons.size(); ++i) {
            const uint8_t* e = v.At(L.garrisons.before + i, 0x40);
            const Garrison& g = s.garrisons[i];
            if (e[0] != g.owner || !SameArmy(g.army, e + 4) || e[0x3C] != g.removable || e[0x3D] != g.x || e[0x3E] != g.y ||
                e[0x3F] != g.z)
                return "garrison " + std::to_string(i);
        }
    }
    {
        const ImageVec v = L.Game(L.monsterIds);
        if (v.count - L.monsterIds.before != s.monsterIds.size()) return "monster identifier count";
        for (size_t i = 0; i < s.monsterIds.size(); ++i) {
            const uint8_t* e = v.At(L.monsterIds.before + i, 8);
            const MonsterIdentifier& m = s.monsterIds[i];
            const uint32_t packed = U32At(e + 4);  // bits 10..15 and 30..31 are stack garbage
            if (U32At(e) != m.id || (packed & 0x3FF) != m.x || ((packed >> 16) & 0x3FF) != m.y || ((packed >> 26) & 0xF) != m.z)
                return "monster identifier " + std::to_string(i);
        }
    }
    {
        const ImageVec v = L.Game(L.dwellings);
        if (v.count - L.dwellings.before != s.dwellings.size()) return "dwelling count";
        for (size_t i = 0; i < s.dwellings.size(); ++i) {
            const uint8_t* e = v.At(L.dwellings.before + i, 0x5C);
            const Dwelling& d = s.dwellings[i];
            bool same = e[0] == d.type && e[1] == d.subtype && SameArmy(d.guards, e + 0x1C) && e[0x54] == d.x &&
                        e[0x55] == d.y && e[0x56] == d.z && e[0x57] == d.owner && e[0x58] == d.unknown58;
            for (int k = 0; k < 4; ++k)
                same = same && I32At(e + 4 + 4 * k) == d.creatures[k] && int16_t(e[0x14 + 2 * k] | e[0x15 + 2 * k] << 8) == d.counts[k];
            if (!same) return "dwelling " + std::to_string(i);
        }
    }
    {
        const ImageVec v = L.Game(L.boats);
        if (v.count - L.boats.before != s.boats.size()) return "boat count";
        for (size_t i = 0; i < s.boats.size(); ++i) {
            const uint8_t* e = v.At(L.boats.before + i, 0x28);
            const Boat& b = s.boats[i];
            auto u16 = [&](int off) { return uint16_t(e[off] | e[off + 1] << 8); };
            const uint32_t packed = U32At(e + 7);  // bits 10..15 and 30..31 are stack garbage
            if (u16(0) != b.x || u16(2) != b.y || u16(4) != b.z || e[6] != b.obscuring ||
                (b.obscuring && ((packed & 0x3FF) != b.px || ((packed >> 16) & 0x3FF) != b.py || ((packed >> 26) & 0xF) != b.pz)) ||
                I32At(e + 0xC) != b.cellObjectType || e[0x10] != b.cellEntrance || U32At(e + 0x14) != b.cellSetup ||
                e[0x18] != b.active || e[0x19] != b.index || e[0x1A] != b.subtype || e[0x1B] != b.unknown1b ||
                e[0x1C] != b.owner || I32At(e + 0x20) != b.hero || e[0x24] != b.unknown24)
                return "boat " + std::to_string(i) + " (" + std::to_string(u16(0)) + "," + std::to_string(u16(2)) + "," +
                       std::to_string(u16(4)) + " vs " + std::to_string(b.x) + "," + std::to_string(b.y) + "," +
                       std::to_string(b.z) + "; obscuring " + std::to_string(e[6]) + "/" + std::to_string(b.obscuring) +
                       "; cell type " + std::to_string(I32At(e + 0xC)) + "/" + std::to_string(b.cellObjectType) +
                       "; active " + std::to_string(e[0x18]) + "/" + std::to_string(b.active) + "; index " +
                       std::to_string(e[0x19]) + "/" + std::to_string(b.index) + "; owner " + std::to_string(e[0x1C]) +
                       "/" + std::to_string(b.owner) + "; hero " + std::to_string(I32At(e + 0x20)) + "/" +
                       std::to_string(b.hero) + ")";
        }
    }
    if (s.grail.set && !afterNewMap) {  // randomizeHolyGrail moves it
        const uint8_t* g = L.game + 0x1f690;
        if (uint16_t(g[0] | g[1] << 8) != s.grail.x || uint16_t(g[2] | g[3] << 8) != s.grail.y || g[4] != s.grail.z ||
            g[5] != s.grail.radius)
            return "grail";
    }
    {  // quests (+0xB0), then the huts' and guards' quest pointers into that list
        const ImageVec qv = L.Map(L.quests);
        if (qv.count - L.quests.before != s.quests.size()) return "quest count";
        for (size_t i = 0; i < s.quests.size(); ++i) {
            const uint8_t* e = Ptr(qv.At(L.quests.before + i, 4));
            const std::string d = e ? QuestDiff(s.quests[i], e, afterNewMap) : "null";
            if (!d.empty()) return "quest " + std::to_string(i) + ": " + d;
        }
        auto sameQuest = [&](int32_t ours, uint32_t theirs) {
            if (ours < 0) return theirs == 0;
            return size_t(ours) < s.quests.size() && theirs == U32At(qv.At(L.quests.before + size_t(ours), 4));
        };
        const ImageVec hv = L.Map(L.seerHuts);
        if (hv.count - L.seerHuts.before != s.seerHuts.size()) return "seer hut count";
        for (size_t i = 0; i < s.seerHuts.size(); ++i) {
            const uint8_t* e = hv.At(L.seerHuts.before + i, 0x13);
            const SeerHut& h = s.seerHuts[i];
            uint32_t m1, m2;
            RewardMasks(h.rewardType, m1, m2);
            if (!sameQuest(h.quest, U32At(e)) || e[4] != h.visited || I32At(e + 5) != h.rewardType ||
                ((U32At(e + 9) ^ uint32_t(h.reward)) & m1) != 0 || ((U32At(e + 0xD) ^ uint32_t(h.reward2)) & m2) != 0 ||
                e[0x11] != h.name || e[0x12] != 0)
                return "seer hut " + std::to_string(i);
        }
        const ImageVec gv = L.Map(L.questGuards);
        if (gv.count - L.questGuards.before != s.questGuards.size()) return "quest guard count";
        for (size_t i = 0; i < s.questGuards.size(); ++i) {
            const uint8_t* e = gv.At(L.questGuards.before + i, 5);
            if (!sameQuest(s.questGuards[i].quest, U32At(e)) || e[4] != s.questGuards[i].visited)
                return "quest guard " + std::to_string(i);
        }
    }
    return CompareTowns(s, L);
}

void SetTownState(uint8_t* g, const ObjectReadContext& ctx) {
    for (size_t k = 0; k < 8; ++k) {
        std::memcpy(g + o::kTownType + 4 * k, &ctx.townTypes[k], 4);
        const size_t slot = kSlotOffset + kSlotSize * k;
        g[a::kMapInfo + slot] = ctx.header->U8(slot);
        g[a::kMapInfo + slot + 1] = ctx.header->U8(slot + 1);
    }
    std::memcpy(g + a::kMapKind, &ctx.mapKind, 4);
    ref::SetRefMode(ctx.resourceMode);
}

void RandomTownState(std::mt19937& rng, MapHeader& header, ObjectReadContext& ctx) {
    auto flag = [&]() -> uint8_t { return rng() % 10 == 0 ? uint8_t(rng()) : uint8_t(rng() % 2); };
    for (size_t k = 0; k < 8; ++k) {
        header.SetU8(kSlotOffset + kSlotSize * k, flag());
        header.SetU8(kSlotOffset + kSlotSize * k + 1, flag());
        ctx.townTypes[k] = rng() % 10 == 0 ? int32_t(rng() % 40) - 20 : int32_t(rng() % 9);
    }
    ctx.header = &header;
    ctx.mapKind = int32_t(rng() % 3);
    ctx.resourceMode = int32_t(rng() % 4);
}

std::string CompareCellObjects(const MapBody& m, const uint8_t* fm) {
    const uint8_t* cells = Ptr(fm + 0xD0);
    if (!cells || U32At(cells - 4) != m.cells.size()) return "cell count";
    for (size_t i = 0; i < m.cells.size(); ++i) {
        const uint8_t* c = cells + i * kCellSize;
        if (U32At(c) != m.cells[i].setup || uint16_t(c[0xC] | c[0xD] << 8) != m.cells[i].flags ||
            I32At(c + 0x1E) != m.cells[i].objectType)
            return "cell " + std::to_string(i);
    }
    return {};
}

bool InitSeerHutTexts(MapStand& st, h3::game::GameTexts& texts) {
    uint8_t* names = At<uint8_t>(o::kSeerNames);
    std::memcpy(names + 8, names + 4, 4);  // end := begin (the old strings leak)
    if (ref::CallFast<uint8_t>(o::kInitSeerHut) != 1) return false;
    *At<uint32_t>(o::kSeerNamesPtr) = uint32_t(o::kSeerNames);
    const h3::res::ExeImage exe;  // the seerhut.txt loader takes nothing from the exe
    if (!h3::game::RunTextInit(h3::game::TextInit::SeerHut, st.rc, exe, h3::game::TextExeData{}, texts)) return false;
    const ImageVec v = Vec(names, 0x10);
    if (v.count != texts.seerHut.names.size()) return false;
    for (size_t i = 0; i < v.count; ++i)
        if (VcStr(v.At(i, 0x10)) != texts.seerHut.names[i]) return false;
    return true;
}

std::vector<h3::game::ArtifactInfo> ArtifactsWithNames(const TraitTables& t) {
    std::vector<h3::game::ArtifactInfo> arts = t.arts;
    for (size_t i = 0; i < arts.size(); ++i) {
        const char* name = reinterpret_cast<const char*>(Ptr(t.artTable + i * 0x20));
        arts[i].name = name ? name : "";
    }
    return arts;
}

void ClearLists(uint8_t* game, uint8_t* fm) {
    // Each list emptied by the image's own vector::erase(begin, end) where the element owns memory (strings, quests,
    // texts), so its elements are destroyed as the image's clear() does (GOG; the other lists, and other builds, just
    // drop their elements). Emptying them by hand before the image's own clear() in NewfullMap::read leaked every
    // map's elements (megabytes per map test with H3_FULL).
    struct List {
        uint32_t offset, erase;  // erase: VECTOR_ERASE of the element type, GOG
    };
    static const List kMapLists[] = {
        {0x30, 0x506cc0},  // TreasureData
        {0x40, 0x5070a0},  // MonsterData
        {0x50, 0x507480},  // BlackBoxData
        {0x60, 0x507840},  // TSeerHut
        {0x70, 0x507dd0},  // TQuestGuard
        {0x80, 0x508150},  // TTimedEvent
        {0x90, 0x5085a0},  // TTownEvent
        {0xA0, 0x5086d0},  // HeroPlaceholderData
        {0xB0, 0},         // CMapObjectData*
        {0xC0, 0},         // RandomDwellingData
    };
    static const List kGameLists[] = {
        {0x21610, 0x4d0750},  // town
        {0x94, 0x508730},     // TownExtra
        {0x4e378, 0x4d0b10},  // Sign
        {0x4e388, 0x4d0e10},  // mine
        {0x4e398, 0x508860},  // generator
        {0x4e3a8, 0},         // garrison
        {0x4e3b8, 0x4d1360},  // boat
        {0x1f680, 0x4d03e0},  // TBlackMarket
        {0x4e3c8, 0},         // type_university
        {0x4e3d8, 0x4d4d20},  // type_creature_bank
        {0x4e7bc, 0},         // monster identifiers
    };
    const bool gog = ref::CurrentBuild() == ref::Build::Gog;
    auto clear = [gog](uint8_t* v, uint32_t erase) {
        const uint32_t first = U32At(v + 4), last = U32At(v + 8);
        if (gog && erase && first && last != first &&
            throwcatch::CallGuarded([&] { ref::CallThis<uint32_t>(erase, static_cast<void*>(v), first, last); }) == 0)
            return;
        std::memcpy(v + 8, v + 4, 4);
    };
    // The map objects' data (+0xb0: quests and the other CMapObjectData) deleted through their virtual destructors,
    // as NewfullMap::close does (`delete m_mapObjectData[i]`: the scalar deleting destructor, slot 0, flag 1).
    if (gog)
        for (uint32_t e = U32At(fm + 0xb4), last = U32At(fm + 0xb8); e && e < last; e += 4)
            if (const uint32_t obj = U32At(reinterpret_cast<const uint8_t*>(uintptr_t(e))))
                throwcatch::CallGuarded([&] {
                    const uint32_t vft = U32At(reinterpret_cast<const uint8_t*>(uintptr_t(obj)));
                    ref::CallThis<void>(U32At(reinterpret_cast<const uint8_t*>(uintptr_t(vft))),
                                        reinterpret_cast<void*>(uintptr_t(obj)), 1);
                });
    for (const List& l : kMapLists) clear(fm + l.offset, l.erase);
    for (const List& l : kGameLists) clear(game + l.offset, l.erase);
}

std::vector<h3::game::CreatureInfo> ImageCreatures() {
    CHECK_EQ(int(ref::CallFast<uint8_t>(o::kInitCreatures)), 1);
    if (U32At(At<const uint8_t>(o::kCreaturesPtr)) == 0) *At<uint32_t>(o::kCreaturesPtr) = uint32_t(o::kCreatureTable);
    const uint8_t* t = Ptr(At<const uint8_t>(o::kCreaturesPtr));
    std::vector<h3::game::CreatureInfo> out(h3::game::kCreatureCount);
    for (size_t i = 0; i < out.size(); ++i) {
        out[i].town = I32At(t + 0x74 * i);
        out[i].level = I32At(t + 0x74 * i + 4);
        out[i].grow = I32At(t + 0x74 * i + 0x44);
    }
    return out;
}

bool DwellingTablesMatch() {
    for (int i = 0; i < h3::game::kDwellingSubtypeCount; ++i)
        if (I32At(At<const uint8_t>(o::kDwellingTable) + 4 * i) != h3::game::kDwellingCreatures[i]) return false;
    for (int i = 0; i < h3::game::kDwelling4SubtypeCount; ++i)
        for (int k = 0; k < 4; ++k)
            if (I32At(At<const uint8_t>(o::kDwelling4Table) + 16 * i + 4 * k) != h3::game::kDwelling4Creatures[i][k]) return false;
    return true;
}

std::string CompareTemplateFields(const ObjectTemplate& o, const uint8_t* e) {
    if (VcStr(e) != o.defName) return "name";
    if (e[0x10] != o.width || e[0x11] != o.height) return "size";
    if (U64At(e + 0x14) != o.colors || U64At(e + 0x1C) != o.passability || U64At(e + 0x24) != o.shadow ||
        U64At(e + 0x2C) != o.entrances)
        return "masks";
    if (U32At(e + 0x34) != o.terrains || I32At(e + 0x38) != o.type || I32At(e + 0x3C) != o.subtype || e[0x40] != o.flat ||
        uint16_t(e[0x42] | e[0x43] << 8) != o.index)
        return "type/subtype/flat";
    return {};
}

std::vector<std::string> g_resErrors;

void __fastcall RecordResError(const char* func, int type, const char* name) {
    g_resErrors.push_back(std::string(func ? func : "") + "|" + std::to_string(type) + "|" + (name ? name : ""));
}

uint8_t* NewGame() {
    uint8_t* g = static_cast<uint8_t*>(ref::CallCdecl<void*>(o::kNew, unsigned(a::kGameSize)));
    std::memset(g, 0, a::kGameSize);
    ref::CallThis<void*>(o::kGameCtor, static_cast<void*>(g));
    leaktrace::TrackObject(g, leaktrace::kGameDtor);  // destroyed after the test (leak_trace.h)
    return g;
}

void SetTemplates(uint8_t* fm, const std::vector<ObjectTemplate>& templates) {
    const size_t nt = templates.size();
    uint8_t* templ = static_cast<uint8_t*>(ref::CallCdecl<void*>(o::kNew, unsigned(nt * 0x44 + 4)));
    leaktrace::Track(templ);
    std::memset(templ, 0, nt * 0x44);
    for (size_t i = 0; i < nt; ++i) {
        uint8_t* e = templ + i * 0x44;
        const ObjectTemplate& tp = templates[i];
        e[0x10] = tp.width;
        e[0x11] = tp.height;
        std::memcpy(e + 0x14, &tp.colors, 8);
        std::memcpy(e + 0x1C, &tp.passability, 8);
        std::memcpy(e + 0x24, &tp.shadow, 8);
        std::memcpy(e + 0x2C, &tp.entrances, 8);
        std::memcpy(e + 0x38, &tp.type, 4);
        std::memcpy(e + 0x3C, &tp.subtype, 4);
        e[0x40] = tp.flat;
    }
    const uint32_t tb = uint32_t(uintptr_t(templ)), te = uint32_t(uintptr_t(templ + nt * 0x44));
    std::memcpy(fm + 4, &tb, 4);
    std::memcpy(fm + 8, &te, 4);
    std::memcpy(fm + 12, &te, 4);
}

bool ParseToObjects(const std::vector<uint8_t>& bytes, const TraitTables& t, const TemplateContext& tctx, Parsed& p) {
    MemoryMapFile f(bytes);
    ScenarioReadContext c;
    c.artifacts = &t.arts;
    c.spells = &t.spells;
    p.scenario.heroMayBeHiredBy.fill(0xFF);  // as a new game starts: every hero for every player
    if (ReadScenario(f, p.h, p.scenario, c) != ScenarioResult::Ok) return false;
    p.bodyAt = f.Position();
    if (!InitMapBody(p.body, p.h.Size(), p.h.U8(0x1C))) return false;
    if (ReadMapLayer(f, p.body, 0) < 0) return false;
    if (p.body.underground && ReadMapLayer(f, p.body, 1) < 0) return false;
    p.templatesAt = f.Position();
    uint32_t n = 0;
    if (f.Read(&n, 4) != 4) return false;
    p.templates.resize(n);
    for (uint32_t i = 0; i < n; ++i) {
        const int r = ReadObjectTemplate(f, p.templates[i], tctx);
        if (r != 1 && r != kTemplateNoMask) return false;
    }
    if (f.Read(&p.objectCount, 4) != 4) return false;
    p.objectsAt = f.Position();
    return true;
}

void TableHeroClasses(GameStart& st) {
    for (int i = 0; i < h3::game::kHeroCount; ++i)
        st.heroClasses[size_t(i)] = I32At(At<const uint8_t>(o::kHeroInfo) + 0x5c * i + 8);
}

void PutHeroState(uint8_t* g, const ScenarioState& s, const GameStart& st) {
    for (int i = 0; i < h3::game::kHeroCount; ++i) {
        uint8_t* e = g + o::kSetups + size_t(i) * kHeroSetupSize;
        const uint8_t* m = s.Setup(i);
        std::memcpy(e, m, kBiographyOffset);
        std::memcpy(e + kBiographyOffset + 16, m + kBiographyOffset + 16, kHeroSetupSize - kBiographyOffset - 16);
        const std::string& bio = s.biographies[size_t(i)];
        if (VcStr(e + kBiographyOffset) != bio)
            ref::CallThis<void*>(o::kStrAssign, static_cast<void*>(e + kBiographyOffset), bio.c_str(), unsigned(bio.size()));
        std::memcpy(g + o::kHeroClass + 0x492 * size_t(i), &st.heroClasses[size_t(i)], 4);
    }
    std::memcpy(g + o::kHeroOwner, s.heroOwner.data(), s.heroOwner.size());
    std::memcpy(g + o::kHiredBy, s.heroMayBeHiredBy.data(), 4 * s.heroMayBeHiredBy.size());
    std::memcpy(g + o::kTownType, st.townType.data(), 4 * st.townType.size());
    std::memcpy(g + o::kHeroMaybe, st.heroMaybe.data(), 4 * st.heroMaybe.size());
    std::memcpy(g + o::kHeroMaybeBefore, &st.heroMaybeBefore, 4);
    std::memcpy(At<void>(o::kLobbyHeroes), st.lobbyHeroes.data(), 4 * st.lobbyHeroes.size());
    *At<uint8_t>(a::kCampaignFlag) = st.campaign ? 1 : 0;
}

std::string CompareHeroState(const uint8_t* g, const ScenarioState& s, const GameStart& st,
                             const std::array<bool, h3::game::kHeroCount>& maskPos) {
    auto word = [](const uint8_t* q) { return uint16_t(q[0] | q[1] << 8); };
    for (int i = 0; i < h3::game::kHeroCount; ++i) {
        const uint8_t* e = g + o::kSetups + size_t(i) * kHeroSetupSize;
        const uint8_t* m = s.Setup(i);
        const bool mask = maskPos[size_t(i)];
        const uint16_t mx = mask ? 0x03FF : 0xFFFF, my = mask ? 0x3FFF : 0xFFFF;
        if (std::memcmp(e, m, 0x301) != 0 || ((word(e + 0x301) ^ word(m + 0x301)) & mx) != 0 ||
            ((word(e + 0x303) ^ word(m + 0x303)) & my) != 0 || std::memcmp(e + 0x305, m + 0x305, 3) != 0 ||
            std::memcmp(e + kBiographyOffset + 16, m + kBiographyOffset + 16, kHeroSetupSize - kBiographyOffset - 16) != 0) {
            auto byteMask = [&](size_t k) -> uint8_t {
                if (k >= kBiographyOffset && k < kBiographyOffset + 16) return 0;
                if (mask && k == 0x302) return 0x03;
                if (mask && k == 0x304) return 0x3F;
                return 0xFF;
            };
            size_t k = 0;
            while (k < kHeroSetupSize && ((e[k] ^ m[k]) & byteMask(k)) == 0) ++k;
            char buf[96];
            std::snprintf(buf, sizeof buf, "hero setup %d +0x%03x: %02x vs %02x", i, unsigned(k),
                          k < kHeroSetupSize ? e[k] : 0u, k < kHeroSetupSize ? m[k] : 0u);
            return buf;
        }
        if (VcStr(e + kBiographyOffset) != s.biographies[size_t(i)]) return "biography " + std::to_string(i);
    }
    if (std::memcmp(g + o::kHeroOwner, s.heroOwner.data(), s.heroOwner.size()) != 0) return "heroOwner";
    if (std::memcmp(g + o::kHiredBy, s.heroMayBeHiredBy.data(), 4 * s.heroMayBeHiredBy.size()) != 0)
        return "heroMayBeHiredBy";
    if (std::memcmp(g + o::kHeroMaybe, st.heroMaybe.data(), 4 * st.heroMaybe.size()) != 0) return "heroMaybe";
    if (I32At(g + o::kHeroMaybeBefore) != st.heroMaybeBefore) return "heroMaybe[-1]";
    if (std::memcmp(At<void>(o::kLobbyHeroes), st.lobbyHeroes.data(), 4 * st.lobbyHeroes.size()) != 0)
        return "lobby heroes";
    return {};
}

bool LoadLibraries(MapStand& st, uint8_t* fm, ObjectImageRegistry& registry, ObjectLibrary& library) {
    size_t entries = 0;
    for (size_t t = 0; t < library.size(); ++t) entries += Vec(fm + o::kLibrary + 0x10 * t, 0x44).count;
    if (entries == 0) ref::CallThis<void>(o::kLoadTemplates, static_cast<void*>(fm));
    if (LoadObjectTypeTemplates(st.rc, registry, library) != 0) return false;
    for (size_t t = 0; t < library.size(); ++t) {
        const ImageVec v = Vec(fm + o::kLibrary + 0x10 * t, 0x44);
        if (v.count != library[t].size()) return false;
        for (size_t j = 0; j < v.count; ++j) {
            ObjectTemplate e = library[t][j];
            e.index = uint16_t(v.At(j, 0x44)[0x42] | v.At(j, 0x44)[0x43] << 8);
            if (!CompareTemplateFields(e, v.At(j, 0x44)).empty()) return false;
        }
    }
    return true;
}

std::string CompareLibraryIndex(const ObjectLibrary& ours, const uint8_t* fm) {
    for (size_t t = 0; t < ours.size(); ++t) {
        const ImageVec v = Vec(fm + o::kLibrary + 0x10 * t, 0x44);
        if (v.count != ours[t].size()) return "library type " + std::to_string(t) + " count";
        for (size_t j = 0; j < v.count; ++j)
            if (uint16_t(v.At(j, 0x44)[0x42] | v.At(j, 0x44)[0x43] << 8) != ours[t][j].index)
                return "library type " + std::to_string(t) + " entry " + std::to_string(j) + " index";
    }
    return {};
}

// Compares our header with the image's NewSMapHeader at hdr; returns an empty string or the first difference.
bool HeaderPointerByte(size_t off) {
    if (off >= 0x20 && off < 0x30) return true;     // vector<int> of placeholders
    if (off >= 0x2C0 && off < 0x2F0) return true;   // map and strings
    if (off >= kSlotOffset && off < kSlotOffset + 8 * kSlotSize) {
        const size_t in = (off - kSlotOffset) % kSlotSize;
        if (in >= 0x34) return true;                // vector of slot heroes (+ allocator byte)
    }
    return false;
}

std::string CompareHeader(const MapHeader& h, const uint8_t* hdr) {
    for (size_t off = 0; off < kHeaderSize; ++off)
        if (!HeaderPointerByte(off) && h.raw[off] != hdr[off]) return "byte +" + std::to_string(off);
    if (VcStr(hdr + 0x2D0) != h.name) return "name '" + VcStr(hdr + 0x2D0) + "' vs '" + h.name + "'";
    if (VcStr(hdr + 0x2E0) != h.description) return "description";
    {
        const uint8_t *b = Ptr(hdr + 0x24), *e = Ptr(hdr + 0x28);
        const size_t n = b ? size_t(e - b) / 4 : 0;
        if (n != h.placeholders.size()) return "placeholder count";
        for (size_t k = 0; k < n; ++k)
            if (int32_t(U32At(b + 4 * k)) != h.placeholders[k]) return "placeholder " + std::to_string(k);
    }
    for (size_t i = 0; i < 8; ++i) {
        const uint8_t* s = hdr + kSlotOffset + kSlotSize * i;
        const uint8_t *b = Ptr(s + 0x38), *e = Ptr(s + 0x3C);
        const size_t n = b ? size_t(e - b) / 0x14 : 0;
        const auto& v = h.slotHeroes[i];
        if (n != v.size()) return "slot " + std::to_string(i) + " hero count";
        for (size_t k = 0; k < n; ++k)
            if (int32_t(U32At(b + 0x14 * k)) != v[k].id || VcStr(b + 0x14 * k + 4) != v[k].name)
                return "slot " + std::to_string(i) + " hero " + std::to_string(k);
    }
    {
        // VC6 std::map<int, type_map_hero_info>: +0x2C4 head; node {left, parent, right, key +0xC, portrait +0x10,
        // string +0x14, players +0x24}; _Nil is the left child of the leftmost node.
        const uint8_t* head = Ptr(hdr + 0x2C4);
        std::vector<std::pair<int32_t, CustomHero>> theirs;
        if (head && Ptr(head) != head) {
            const uint8_t* nil = Ptr(Ptr(head));
            struct Walk {
                const uint8_t* nil;
                std::vector<std::pair<int32_t, CustomHero>>& out;
                void Go(const uint8_t* n) {
                    if (!n || n == nil) return;
                    Go(Ptr(n));
                    CustomHero c;
                    c.portrait = int32_t(U32At(n + 0x10));
                    c.name = VcStr(n + 0x14);
                    c.players = uint8_t(U32At(n + 0x24));
                    out.push_back({int32_t(U32At(n + 0xC)), c});
                    Go(Ptr(n + 8));
                }
            } w{nil, theirs};
            w.Go(Ptr(head + 4));
        }
        if (theirs.size() != h.customHeroes.size()) return "custom hero count";
        size_t k = 0;
        for (const auto& kv : h.customHeroes) {
            const auto& t = theirs[k++];
            if (t.first != kv.first || t.second.portrait != kv.second.portrait || t.second.name != kv.second.name ||
                t.second.players != kv.second.players)
                return "custom hero " + std::to_string(kv.first);
        }
    }
    return {};
}

// Compares our scenario state with the image's game object g; returns an empty string or the first difference.
std::string CompareScenario(const ScenarioState& s, const uint8_t* g, bool heroes) {
    if (std::memcmp(g + 0x04, s.disabledShrines.data(), s.disabledShrines.size()) != 0) return "disabledShrines";
    if (std::memcmp(g + 0x4a, s.disabledSpells.data(), s.disabledSpells.size()) != 0) return "disabledSpells";
    for (int hero = 0; heroes && hero < h3::game::kHeroCount; ++hero) {
        const uint8_t* t = g + 0xA4 + size_t(hero) * kHeroSetupSize;
        const uint8_t* o = s.Setup(hero);
        for (size_t k = 0; k < kHeroSetupSize; ++k)
            if ((k < kBiographyOffset || k >= kBiographyOffset + 16) && t[k] != o[k])
                return "hero setup " + std::to_string(hero) + " +" + Hex(k);
        if (VcStr(t + kBiographyOffset) != s.biographies[size_t(hero)]) return "biography " + std::to_string(hero);
    }
    if (heroes && std::memcmp(g + 0x4df18, s.heroOwner.data(), s.heroOwner.size()) != 0) return "heroOwner";
    if (heroes && std::memcmp(g + 0x4dfb4, s.heroMayBeHiredBy.data(), 4 * s.heroMayBeHiredBy.size()) != 0)
        return "heroMayBeHiredBy";
    for (size_t i = 0; i < s.artifactBanned.size(); ++i)
        if (g[0x4e2b4 + i] != s.artifactBanned[i]) return "artifactBanned " + std::to_string(i);
    if (std::memcmp(g + 0x4e658, s.bannedSkills.data(), s.bannedSkills.size()) != 0) return "bannedSkills";
    {
        const uint8_t *b = Ptr(g + 0x4e64c), *e = Ptr(g + 0x4e650);
        const size_t n = b ? size_t(e - b) / 0x14 : 0;
        if (n != s.rumors.size()) return "rumor count " + std::to_string(n) + " vs " + std::to_string(s.rumors.size());
        for (size_t k = 0; k < n; ++k)
            if (VcStr(b + 0x14 * k) != s.rumors[k].text || b[0x14 * k + 0x10] != s.rumors[k].used)
                return "rumor " + std::to_string(k);
    }
    const int32_t* size = At<int32_t>(a::kMapSize);
    if (size[0] != s.mapWidth || size[1] != s.mapHeight) return "map size";
    return {};
}

// Our events against the image's list at NewfullMap+0x80 (every field the reader writes; +2F is padding).
std::string CompareEvents(const std::vector<TimedEvent>& ours, const uint8_t* fm) {
    size_t n = Vec(fm + 0x80, 0x34).count;
#ifdef H3_HD_STAND
    // SoD_SP keeps its settings in a last event that never comes (h3/save/sodsp_save.h): the day games on the stand
    // start without ours, so the image has one more.
    if (n == ours.size() + 1) {
        constexpr uint16_t kPeriod = 0x493;  // SoD_SP's own test (0x1001a6e0)
        const uint8_t* last = Ptr(fm + 0x84) + (n - 1) * 0x34;
        const uint16_t firstDay = uint16_t(last[0x30] | last[0x31] << 8), period = uint16_t(last[0x32] | last[0x33] << 8);
        if (!last[0x2C] && !last[0x2D] && !last[0x2E] && firstDay == 0 && (period == 0 || period >= kPeriod)) --n;
    }
#endif
    if (n != ours.size()) return "event count " + std::to_string(n) + " vs " + std::to_string(ours.size());
    const uint8_t* b = Ptr(fm + 0x84);
    for (size_t i = 0; i < n; ++i) {
        const uint8_t* e = b + i * 0x34;
        const TimedEvent& o = ours[i];
        bool same = VcStr(e) == o.text && e[0x2C] == o.players && e[0x2D] == o.humans && e[0x2E] == o.computers &&
                    uint16_t(e[0x30] | e[0x31] << 8) == o.firstDay && uint16_t(e[0x32] | e[0x33] << 8) == o.period;
        for (int k = 0; k < 7; ++k) same = same && int32_t(U32At(e + 0x10 + 4 * k)) == o.resources[k];
        if (!same) return "event " + std::to_string(i);
    }
    return {};
}

std::string ComparePlacedCells(const MapBody& m, const uint8_t* fm) {
    if (I32At(fm + 0xD4) != m.size || fm[0xD8] != m.underground) return "size/underground";
    const uint8_t* cells = Ptr(fm + 0xD0);
    if (!cells || U32At(cells - 4) != m.cells.size()) return "cell count";
    auto u16 = [](const uint8_t* q) { return uint16_t(q[0] | q[1] << 8); };
    for (size_t i = 0; i < m.cells.size(); ++i) {
        const uint8_t* c = cells + i * kCellSize;
        const MapCell& o = m.cells[i];
        std::string what;
        if (U32At(c) != o.setup) what += " setup";
        if (c[4] != o.terrain || c[5] != o.terrainSprite || c[6] != o.river || c[7] != o.riverSprite || c[8] != o.road ||
            c[9] != o.roadSprite)
            what += " terrain";
        if (u16(c + 0xC) != o.flags) what += " flags";
        const ImageVec d = Vec(c + 0xE, 4);
        bool same = d.count == o.draws.size();
        for (size_t k = 0; same && k < d.count; ++k) {
            const uint8_t* e = d.At(k, 4);
            same = u16(e) == o.draws[k].object && e[2] == o.draws[k].tile && e[3] == o.draws[k].layer;
        }
        if (!same) what += " draws";
        if (I32At(c + 0x1E) != o.objectType || int16_t(u16(c + 0x22)) != o.objectSubtype) what += " type";
        if (u16(c + 0x24) != o.drawnObject) what += " drawn object";
        if (!what.empty()) {
            const size_t n = size_t(m.size) * size_t(m.size);
            return "cell " + std::to_string(i % size_t(m.size)) + "," + std::to_string((i % n) / size_t(m.size)) + "," +
                   std::to_string(i / n) + ":" + what;
        }
    }
    const uint8_t* vision = Ptr(At<const uint8_t>(a::kTileVision));
    if (!vision || m.tileVision.size() != 2 * m.cells.size() ||
        std::memcmp(vision, m.tileVision.data(), m.tileVision.size()) != 0)
        return "visibility";
    return {};
}

}  // namespace h3mtest

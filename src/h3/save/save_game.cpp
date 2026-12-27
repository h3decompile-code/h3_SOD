#include "h3/save/save_game.h"

#include <cstring>

#include "h3/game/spells.h"
#include "h3/game/victory.h"
#include "h3/map/map_ids.h"
#include "h3/map/player_record.h"
#include "h3/mod/options.h"
#include "h3/mod/sodsp_state.h"
#include "h3/save/save_ids.h"
#include "h3/save/save_io.h"
#include "h3/save/save_records.h"
#include "h3/save/sodsp_save.h"

namespace h3::save {

using namespace io;

QuestTail DefaultQuestTail(int32_t type) {
    QuestTail t;
    if (type == quest_type::kDefeatHero) {  // type_defeat_hero_quest: +0x44 = −1, +0x48 = 0
        t.f44 = 0xFFFFFFFFu;
        t.f48 = 0;
    } else if (type == quest_type::kDefeatMonster) {  // type_monster_quest: +0x44 |= 0x3ff (the rest is heap), +0x48 = +0x4c = −1
        t.f44 = 0x3FF;
        t.f48 = 0xFFFF;
        t.f4c = 0xFF;
    }
    return t;
}

int WriteString16(SaveFile& f, const std::string& s) {
    // ENG 0x4bb820 (0x4bb920): the length dword's low word is written (2 bytes), then the word decides.
    const uint32_t length = uint32_t(s.size());
    if (Short(Dword(f, length, 2), 2)) return -1;
    const int16_t len = int16_t(length);
    if (len <= 0) return len < 0 ? -1 : 0;
    // H3Malloc(len + 1) zeroed, strcpy of the C string (stops at an embedded NUL), write(buffer, len). A C string
    // longer than the word (a size above 0x7fff) overruns the heap buffer (GF-IO-12).
    const size_t n = std::strlen(s.c_str());
    if (n > size_t(len)) return kNotReproduced;
    std::vector<uint8_t> buffer(size_t(len) + 1, 0);
    std::memcpy(buffer.data(), s.c_str(), n < size_t(len) ? n : size_t(len));
    if (f.Write(buffer.data(), len) < len) return -1;  // a signed compare (JGE)
    return len;
}

int SaveArmy(SaveFile& f, const int32_t (&types)[game::kArmySlotCount], const int32_t (&counts)[game::kArmySlotCount]) {
    // ENG 0x44a6d0 (0x44af60).
    if (Short(rec::WriteInts(f, types), 0x1c)) return -1;
    return Short(rec::WriteInts(f, counts), 0x1c) ? -1 : 0;
}

int SaveArmy(SaveFile& f, const map::Army& a) { return SaveArmy(f, a.types, a.counts); }

namespace {

// type_obscuring_object::save 0x4d7a20 (0x4d7730): x, y, z (words), +6, the position word +7, +0xc, +0x10, +0x14.
bool SaveObscuring(SaveFile& f, uint16_t x, uint16_t y, uint16_t z, uint8_t b6, uint32_t w7, uint32_t w0c, uint8_t b10,
                   uint32_t w14) {
    if (Short(Word(f, x), 2)) return false;
    if (Short(Word(f, y), 2)) return false;
    if (Short(Word(f, z), 2)) return false;
    if (Short(Byte(f, b6), 1)) return false;
    if (Short(Dword(f, w7), 4)) return false;
    if (Short(Dword(f, w0c), 4)) return false;
    if (Short(Byte(f, b10), 1)) return false;
    return !Short(Dword(f, w14), 4);
}

// A bitset<N> (N ≤ 64) packed into bytes, bit i in byte i / 8.
template <size_t Bytes>
std::array<uint8_t, Bytes> PackBits(uint64_t bits, int n) {
    std::array<uint8_t, Bytes> out{};
    for (int i = 0; i < n; ++i)
        if ((bits >> i) & 1) out[size_t(i >> 3)] = uint8_t(out[size_t(i >> 3)] | (1 << (i & 7)));
    return out;
}

const char* Cstr(const std::string& s) { return s.c_str(); }

}  // namespace

int SaveHero(SaveFile& f, const game::HeroState& h) {
    // ENG 0x4d8330 (0x4d8040). Only the obscuring object's result is checked.
    if (!SaveObscuring(f, uint16_t(h.x), uint16_t(h.y), uint16_t(h.z), h.isVisible, h.mixedPosition,
                       uint32_t(h.objectTypeUnder), h.objectBelowFlag, h.objectBelowSetup))
        return -1;
    Byte(f, uint8_t(h.isFemale));
    Byte(f, h.customBio);
    Dword(f, uint32_t(h.biography.size()));                         // +0x3e2: the string's length
    f.Write(Cstr(h.biography), int32_t(h.biography.size()));        // its data (or "")
    Byte(f, uint8_t(h.owner));
    Byte(f, uint8_t(h.patrolRadius));
    Byte(f, uint8_t(h.moraleBonus));
    Byte(f, uint8_t(h.luckBonus));
    Byte(f, h.backpackCount);
    Byte(f, uint8_t(h.disguisePower));
    Byte(f, uint8_t(h.flyPower));
    Byte(f, uint8_t(h.waterwalkPower));
    Byte(f, uint8_t(h.dimDoorCastCount));
    Byte(f, uint8_t(h.visionPower));
    Byte(f, uint8_t(h.id));
    Byte(f, uint8_t(h.heroClass));
    Byte(f, h.picture);
    Byte(f, h.patrolX);
    Byte(f, h.patrolY);
    Byte(f, h.unk47);
    Byte(f, h.unk48);
    Byte(f, h.levelSeed);
    Byte(f, h.unk90);
    Dword(f, uint32_t(h.destX));
    Dword(f, uint32_t(h.destY));
    Word(f, uint16_t(h.destZ));
    Word(f, uint16_t(h.unk3f));
    Dword(f, uint32_t(h.maxMovement));
    Dword(f, uint32_t(h.movement));
    Dword(f, uint32_t(h.experience));
    Dword(f, uint32_t(h.secSkillCount));
    Word(f, uint16_t(h.spellPoints));
    Word(f, uint16_t(h.level));
    Word(f, uint16_t(h.unk41));
    for (uint32_t v : h.visitedObjects) Dword(f, v);  // +0x57..+0x7b
    for (uint32_t v : h.unk7f) Dword(f, v);           // +0x7f..+0x8b
    Dword(f, h.flags);
    SaveArmy(f, h.armyTypes, h.armyCounts);
    f.Write(h.name, 0xd);
    f.Write(h.secSkill, game::kSecondarySkillCount);
    f.Write(h.secSkillPosition, game::kSecondarySkillCount);
    f.Write(h.primarySkill, game::kPrimarySkillCount);
    f.Write(h.learnedSpells, game::kHeroSpellCount);
    f.Write(h.availableSpells, game::kHeroSpellCount);
    rec::WriteArtifacts(f, h.bodyArtifacts, game::kArtifactSlotCount);  // 0x98 bytes
    rec::WriteArtifacts(f, h.backpack, game::kBackpackSize);       // 0x200 bytes
    f.Write(h.blockedSlots, 0xf);
    Byte(f, h.isSleeping);
    const uint64_t towns = uint64_t(h.visitedTowns[0]) | uint64_t(h.visitedTowns[1]) << 32;
    const std::array<uint8_t, 6> packed = PackBits<6>(towns, 48);
    f.Write(packed.data(), 6);
    return 0;
}

int SaveTown(SaveFile& f, const game::TownState& t) {
    // ENG 0x5bd6f0 (0x5bdb00).
    const uint8_t head[10] = {t.number, uint8_t(t.owner), t.builtThisTurn, t.unk03, t.type,
                              t.x,      t.y,              t.z,             t.boatX, t.boatY};
    for (uint8_t b : head)
        if (Short(Byte(f, b), 1)) return -1;
    if (SaveArmy(f, t.garrisonTypes, t.garrisonCounts) < 0) return -1;
    if (Short(Byte(f, uint8_t(t.garrisonHero)), 1)) return -1;
    if (Short(Byte(f, uint8_t(t.visitingHero)), 1)) return -1;
    if (Short(Byte(f, uint8_t(t.mageLevel)), 1)) return -1;
    if (Short(Byte(f, t.unk32), 1)) return -1;
    Dword(f, uint32_t(t.name.size()), 2);
    f.Write(Cstr(t.name), int32_t(t.name.size()));
    if (Short(rec::WriteInts(f, t.recruits), 0x1c)) return -1;
    rec::WriteInts(f, t.dwellingBonus);  // 0x38 bytes
    if (Short(f.Write(t.guildSpells, game::kGuildLevelCount), game::kGuildLevelCount)) return -1;
    if (Short(rec::WriteInts(f, &t.built, 1), 8)) return -1;
    if (Short(rec::WriteInts(f, &t.builtIncluded, 1), 8)) return -1;
    if (Short(rec::WriteInts(f, &t.buildable, 1), 8)) return -1;
    if (Short(rec::WriteInts(f, &t.spells[0][0], sizeof t.spells / sizeof t.spells[0][0]), 0x78)) return -1;
    // bitset<70> packed into the first 9 of 70 zeroed bytes.
    uint8_t excluded[game::kHeroSpellCount] = {};
    for (int i = 0; i < game::kHeroSpellCount; ++i)
        if ((t.excludedSpells[i >> 5] >> (i & 31)) & 1) excluded[i >> 3] = uint8_t(excluded[i >> 3] | (1 << (i & 7)));
    if (Short(f.Write(excluded, game::kHeroSpellCount), game::kHeroSpellCount)) return -1;
    const uint8_t pond = uint8_t((((uint8_t(t.mysticPondType) & 7) << 3 | (uint8_t(t.mysticPondCount) & 7)) << 1) |
                                 t.manaVortex);
    if (Short(Byte(f, pond), 1)) return -1;
    if (Short(Dword(f, uint32_t(t.portalCreature)), 4)) return -1;
    return Short(Word(f, uint16_t(t.portalCount)), 2) ? -1 : 0;
}

int SavePlayer(SaveFile& f, const PlayerRecord& p) {
    // ENG 0x4ba330 (0x4ba440).
    const uint8_t* r = p.raw.data();
    if (Short(Byte(f, r[0x00]), 1)) return -1;
    if (Short(Byte(f, r[0x01]), 1)) return -1;
    if (Short(Byte(f, r[0x04]), 1)) return -1;
    for (int i = 0; i < map::kHeroListSize; ++i)
        if (Short(Byte(f, r[0x08 + 4 * i]), 1)) return -1;
    if (Short(Byte(f, r[0x28]), 1)) return -1;
    if (Short(Byte(f, r[0x2c]), 1)) return -1;
    if (Short(Byte(f, r[0x30]), 1)) return -1;
    if (Short(Dword(f, U32(r + 0x34)), 4)) return -1;
    if (Short(Byte(f, r[0x38]), 1)) return -1;
    if (Short(f.Write(r + 0x39, 4), 4)) return -1;
    if (Short(Byte(f, r[0x3d]), 1)) return -1;
    if (Short(Byte(f, r[0x3e]), 1)) return -1;
    if (Short(Byte(f, r[0x3f]), 1)) return -1;
    for (int i = 0; i < 0x48; ++i)
        if (Short(Byte(f, r[0x40 + i]), 1)) return -1;
    for (int i = 0; i < game::kResourceCount; ++i)
        if (Short(Dword(f, U32(r + 0x9c + 4 * i)), 4)) return -1;
    for (uint32_t off : {0xb8u, 0xbcu, 0xc0u, 0xc4u})
        if (Short(Dword(f, U32(r + off)), 4)) return -1;
    if (Short(Byte(f, r[0x88]), 1)) return -1;
    const std::array<uint8_t, 2> bits = PackBits<2>(U32(r + 0xe8), 12);
    f.Write(bits.data(), 2);
    return 0;
}

namespace {

// NewSMapHeader::saveVictoryCondition(type, file); the caller ignores the result.
void SaveVictoryCondition(SaveFile& f, const map::MapHeader& h, uint8_t type) {
    if (Short(Byte(f, h.U8(0x31)), 1)) return;
    if (Short(Byte(f, h.U8(0x32)), 1)) return;
    switch (int8_t(type)) {  // MOVSX, then an unsigned compare with 12: negative types write nothing
    case game::kVictoryArtifact: Byte(f, h.U8(0x34)); break;
    case game::kVictoryCreatures:
        Byte(f, h.U8(0x38));
        Dword(f, uint32_t(h.I32(0x3c)));
        break;
    case game::kVictoryResources:
        if (Short(Byte(f, h.U8(0x40)), 1)) return;
        Dword(f, uint32_t(h.I32(0x44)));
        break;
    case game::kVictoryUpgradeTown:
        Byte(f, h.U8(0x48));
        Byte(f, h.U8(0x4c));
        Byte(f, h.U8(0x50));
        if (Short(Byte(f, h.U8(0x54)), 1)) return;
        Byte(f, h.U8(0x55));
        break;
    case game::kVictoryGrail:
    case game::kVictoryCaptureTown:
        Byte(f, h.U8(0x48));
        Byte(f, h.U8(0x4c));
        Byte(f, h.U8(0x50));
        break;
    case game::kVictoryDefeatHero: Byte(f, h.U8(0x64)); break;
    case game::kVictoryDefeatMonster:
        Byte(f, h.U8(0x68));
        Byte(f, h.U8(0x6c));
        Byte(f, h.U8(0x70));
        break;
    case game::kVictoryTransportArtifact:
        Byte(f, h.U8(0x34));
        Byte(f, h.U8(0x48));
        Byte(f, h.U8(0x4c));
        Byte(f, h.U8(0x50));
        break;
    case game::kVictorySurvive: Dword(f, uint32_t(h.I32(0x74))); break;
    default: break;  // flag dwellings, flag mines, all monsters
    }
}

}  // namespace

int SaveMapHeader(SaveFile& f, const map::MapHeader& h) {
    // ENG 0x4c4bd0 (0x4c4cd0).
    // Inlined here: _Refcnt GOG 0x45c1d0 - std::string's reference count of the name/description copies (no saved byte)
    if (Short(f.Write(h.raw.data(), 4), 4)) return -1;
    if (Short(Byte(f, h.U8(0x04)), 1)) return -1;
    if (Short(f.Write(h.raw.data() + 0x18, 4), 4)) return -1;
    if (Short(Byte(f, h.U8(0x1c)), 1)) return -1;
    int r = WriteString16(f, h.name);
    if (r == kNotReproduced) return r;
    if (r < 0) return -1;
    r = WriteString16(f, h.description);
    if (r == kNotReproduced) return r;
    if (r < 0) return -1;
    if (Short(Byte(f, h.U8(0x05)), 1)) return -1;
    Byte(f, h.U8(0x0b));
    for (size_t i = 0; i < game::kPlayerCount; ++i) {
        const size_t s = map::kSlotOffset + map::kSlotSize * i;
        if (Short(Byte(f, h.U8(s + 0x00)), 1)) return -1;
        if (Short(Byte(f, h.U8(s + 0x01)), 1)) return -1;
        if (Short(Byte(f, h.U8(s + 0x04)), 1)) return -1;
        Word(f, h.U16(s + 0x08));
        if (Short(Byte(f, h.U8(s + 0x0a)), 1)) return -1;
        if (Short(Byte(f, h.U8(s + 0x0b)), 1)) return -1;
        if (h.U8(s + 0x0b) != 0) {  // the main town: x and y (low bytes), z (bits 10..13 of the y word, signed)
            if (Short(Byte(f, uint8_t(h.U16(s + 0x14))), 1)) return -1;
            if (Short(Byte(f, uint8_t(h.U16(s + 0x16))), 1)) return -1;
            const int16_t z = int16_t(uint16_t(h.U16(s + 0x16) << 2)) >> 12;
            if (Short(Byte(f, uint8_t(z)), 1)) return -1;
        }
        if (Short(Byte(f, h.U8(s + 0x1c)), 1)) return -1;
        if (h.I32(s + 0x1c) != -1) {
            if (Short(Byte(f, h.U8(s + 0x20)), 1)) return -1;
            // The hero name: a C string at +0x24 (16 bytes before the slot's vector at +0x34).
            const uint8_t* name = h.raw.data() + s + 0x24;
            size_t n = 0;
            while (n < 0x10 && name[n]) ++n;
            if (n == 0x10) return kNotReproduced;  // strlen would run into the vector object
            r = WriteString16(f, std::string(reinterpret_cast<const char*>(name), n));
            if (r < 0) return -1;
        }
    }
    if (Short(Byte(f, h.U8(0x30)), 1)) return -1;
    if (h.U8(0x30) != uint8_t(game::kVictoryNone)) SaveVictoryCondition(f, h, h.U8(0x30));
    if (Short(Byte(f, h.U8(0x7c)), 1)) return -1;
    if (h.U8(0x7c) != uint8_t(game::kLossNone)) {
        switch (int8_t(h.U8(0x7c))) {
        case game::kLossTown:
            Byte(f, h.U8(0x80));
            Byte(f, h.U8(0x84));
            Byte(f, h.U8(0x88));
            break;
        case game::kLossHero: Word(f, h.U16(0x98)); break;
        case game::kLossTime: Word(f, h.U16(0x9c)); break;
        default: break;
        }
    }
    if (Short(Byte(f, h.U8(0x0c)), 1)) return -1;
    if (h.U8(0x0c) != 0 && Short(f.Write(h.raw.data() + 0x0d, 8), 8)) return -1;
    // The custom heroes (std::map<int, type_map_hero_info> at +0x2c0): the size's low byte, then in key order.
    Byte(f, uint8_t(h.customHeroes.size()));
    for (const auto& kv : h.customHeroes) {
        Byte(f, uint8_t(kv.first));
        Byte(f, uint8_t(kv.second.portrait));
        Dword(f, uint32_t(kv.second.name.size()));
        f.Write(Cstr(kv.second.name), int32_t(kv.second.name.size()));
        Byte(f, kv.second.players);
    }
    return 0;
}

int SaveSetupOptions(SaveFile& f, const std::array<uint8_t, 0x1cc>& o) {
    // ENG 0x4bde00 (0x4bdf00). The first 8 bytes are written twice (the original passes `this` both times).
    const uint8_t* r = o.data();
    f.Write(r, 8);
    f.Write(r, 8);
    f.Write(r + 0x10, 0x20);
    f.Write(r + 0x30, 8);
    Byte(f, r[0x38]);
    f.Write(r + 0x39, 0xfb);
    f.Write(r + 0x134, 0x64);
    f.Write(r + 0x198, 8);
    for (size_t i = 0x1a0; i < 0x1a4; ++i) Byte(f, r[i]);
    for (size_t i = 0; i < game::kPlayerCount; ++i) Byte(f, r[0x1a4 + 4 * i]);
    return Short(f.Write(r + 0x1c4, 8), 8) ? -1 : 0;
}

void SaveCampaign(SaveFile& f, const CampaignInfo& c) {
    // ENG 0x48a9d0 (0x48afd0); no write is checked.
    Byte(f, c.cheater);
    Byte(f, c.avgScoreAbove350);
    Byte(f, c.mapIndex);
    Byte(f, uint8_t(c.bigCampaignIndex));
    Byte(f, uint8_t(c.i08));
    Byte(f, c.crossoverArrayIndex);
    Byte(f, uint8_t(c.i10));
    Dword(f, uint32_t(c.text.size()));
    f.Write(Cstr(c.text), int32_t(c.text.size()));
    f.Write(c.b24.data(), 0x15);
    Byte(f, uint8_t(c.scenarios.size()));
    for (const CampaignScenario& e : c.scenarios) {
        Byte(f, e.b00);
        Dword(f, uint32_t(e.i04));
        Dword(f, uint32_t(e.i08));
        Byte(f, e.b10);
        Byte(f, e.b0c);
    }
    Byte(f, uint8_t(c.crossover.size()));
    for (const CrossoverGroup& g : c.crossover) {
        Byte(f, uint8_t(g.heroes.size()));
        for (const game::HeroState& h : g.heroes) SaveHero(f, h);
        Dword(f, uint32_t(g.artifacts.size()), 2);
        for (const game::HeroArtifact& a : g.artifacts) {
            Word(f, uint16_t(a.id));
            Word(f, uint16_t(a.extra));
        }
    }
    Byte(f, uint8_t(c.i6c.size()));
    for (int32_t v : c.i6c) Word(f, uint16_t(v));
}

int SaveSavedGameHeader(SaveFile& f, const SaveGameState& s) {
    // ENG 0x4bc290 (0x4bc390) on the header of SavedGameHeader::reset 0x4bc010 (0x4bc110).
    // "H3SVG" (game::save's strcpy into the zeroed first 8 bytes), "H3SVC" in a campaign (reset's).
    uint8_t magic[8] = {'H', '3', 'S', 'V', uint8_t(s.campaign ? 'C' : 'G'), 0, 0, 0};
    f.Write(magic, 8);
    Dword(f, kSaveVersionCurrent);
    Dword(f, uint32_t(s.mapKind));
    const int32_t stack = f.Write(s.headerStack.data(), 0x20);
    f.Undefined(0, 0x20);
    if (Short(stack, 0x20)) return -1;
    int r = SaveMapHeader(f, s.mapInfo);
    if (r == kNotReproduced) return r;
    if (r < 0) return -1;
    if (SaveSetupOptions(f, s.setupOptions) < 0) return -1;
    // Inlined here: SGameSetupOptions::SGameSetupOptions GOG 0x45ac20 - the local header's defaults, all
    // replaced by SavedGameHeader::reset's copy of g_game->m_setup.
    Word(f, s.campaign);  // MOVZX CX, byte
    if (s.campaign) SaveCampaign(f, s.campaignInfo);
    // The name's C string copied into a 0x15f-byte stack buffer, written whole.
    const size_t n = std::strlen(s.saveName.c_str());
    if (n >= 0x15f) return kNotReproduced;  // strcpy overruns the buffer
    uint8_t buffer[0x15f];
    std::memcpy(buffer, s.nameBuffer.data(), sizeof buffer);
    std::memcpy(buffer, s.saveName.c_str(), n + 1);
    f.Write(buffer, 0x15f);
    f.Undefined(int32_t(n + 1), int32_t(0x15f - n - 1));
    Word(f, uint16_t(s.f1f454));
    Byte(f, uint8_t(s.f1f635));
    f.Write(s.isDead.data(), game::kPlayerCount);
    uint32_t human[game::kPlayerCount];
    for (size_t p = 0; p < game::kPlayerCount; ++p) human[p] = s.players[p].raw[0xe2] != 0 ? 1u : 0u;
    f.Write(human, 0x20);
    Dword(f, uint32_t(s.currentPlayer));
    return 0;
}

namespace {

// game::saveRumours GOG 0x4bbc20 (ENG 0x4bb8e0, RUS 0x4bb9e0): 1 or −1
// (or kNotReproduced).
int SaveRumours(SaveFile& f, const SaveGameState& s) {
    // The current rumour: the C string of char[0x12d] at game+0x4e419 (copied into a std::string first). Without a
    // NUL in its buffer it runs on into the canned rumours' flags (map::RumourCString); past them: not reproduced.
    const std::optional<std::string> text = map::RumourCString(s.rumour);
    if (!text) return kNotReproduced;
    int r = WriteString16(f, *text);
    if (r == kNotReproduced) return r;
    if (r < 0) return -1;
    if (Short(f.Write(s.rumour.cannedUsed.data(), 0x100), 4)) return -1;  // the original checks 4 of the 256 bytes
    if (Short(Dword(f, uint32_t(s.scenario.rumors.size())), 4)) return -1;
    for (const map::Rumor& e : s.scenario.rumors) {
        r = WriteString16(f, e.text);
        if (r == kNotReproduced) return r;
        if (r < 0) return -1;
        if (Short(Byte(f, e.used), 1)) return -1;
    }
    return 1;
}

// The count of the sign, mine and garrison pools: a byte, or a dword with SoD_SP (SaveGameState::sodSpCounts).
int32_t PoolCount(SaveFile& f, size_t n, bool dword) {
    if (dword) return Short(Dword(f, uint32_t(n)), 4) ? 0 : 1;
    return Byte(f, uint8_t(n));
}

// game::saveSignPool 0x4b8f30 (0x4b9040).
int SaveSignPool(SaveFile& f, const std::vector<map::Sign>& signs, bool dword) {
    if (Short(PoolCount(f, signs.size(), dword), 1)) return -1;
    for (const map::Sign& e : signs) {
        const int r = WriteString16(f, e.message);
        if (r == kNotReproduced) return r;
        if (r < 0) return -1;
        if (Short(Byte(f, e.hasMessage), 1)) return -1;
    }
    return 0;
}

// game::saveMinePool 0x4b9240 (0x4b9350): the army's result is not checked.
int SaveMinePool(SaveFile& f, const std::vector<map::Mine>& mines, bool dword) {
    if (Short(PoolCount(f, mines.size(), dword), 1)) return -1;
    for (const map::Mine& e : mines) {
        if (Short(Byte(f, e.owner), 1)) return -1;
        if (Short(Byte(f, e.type), 1)) return -1;
        if (Short(Byte(f, e.abandoned), 1)) return -1;
        SaveArmy(f, e.guards);
        if (Short(Byte(f, e.x), 1)) return -1;
        if (Short(Byte(f, e.y), 1)) return -1;
        if (Short(Byte(f, e.z), 1)) return -1;
    }
    return 0;
}

// generator::save 0x4b83e0 (0x4b84f0): true when the last write wrote 1 byte.
bool SaveGenerator(SaveFile& f, const map::Dwelling& d) {
    Byte(f, d.owner);
    Byte(f, d.type);
    Byte(f, d.subtype);
    for (int32_t c : d.creatures) Byte(f, uint8_t(c));
    rec::WriteInts(f, d.counts);  // 8 bytes
    Byte(f, d.x);
    Byte(f, d.y);
    Byte(f, d.z);
    SaveArmy(f, d.guards);
    return Byte(f, d.unknown58) == 1;
}

// game::saveGarrisonPool 0x4b9580 (0x4b9690): the army and the last byte are not checked.
int SaveGarrisonPool(SaveFile& f, const std::vector<map::Garrison>& garrisons, bool dword) {
    if (Short(PoolCount(f, garrisons.size(), dword), 1)) return -1;
    for (const map::Garrison& e : garrisons) {
        if (Short(Byte(f, e.owner), 1)) return -1;
        SaveArmy(f, e.army);
        if (Short(Byte(f, e.x), 1)) return -1;
        if (Short(Byte(f, e.y), 1)) return -1;
        if (Short(Byte(f, e.z), 1)) return -1;
        Byte(f, e.removable);
    }
    return 0;
}

// game::saveBoatPool 0x4b9900 (0x4b9a10).
int SaveBoatPool(SaveFile& f, const std::vector<map::Boat>& boats, const std::vector<uint32_t>& bits) {
    if (Short(Byte(f, uint8_t(boats.size())), 1)) return -1;
    for (size_t i = 0; i < boats.size(); ++i) {
        const map::Boat& b = boats[i];
        if (Short(Byte(f, b.active), 1)) return -1;
        if (Short(Byte(f, b.index), 1)) return -1;
        if (Short(Byte(f, b.subtype), 1)) return -1;
        if (Short(Byte(f, b.unknown1b), 1)) return -1;
        if (Short(Byte(f, b.owner), 1)) return -1;
        if (Short(Word(f, uint16_t(b.hero)), 2)) return -1;
        if (Short(Byte(f, b.unknown24), 1)) return -1;
        const uint32_t w7 = (uint32_t(b.px) & 0x3ff) | (uint32_t(b.py) & 0x3ff) << 16 | (uint32_t(b.pz) & 0xf) << 26 |
                            (i < bits.size() ? bits[i] : 0);
        if (!SaveObscuring(f, b.x, b.y, b.z, b.obscuring, w7, uint32_t(b.cellObjectType), b.cellEntrance, b.cellSetup))
            return -1;
    }
    return 0;
}

// One element of a saved vector as its file bytes: a dword (a packed position, an artifact id) or a 16-byte RAW
// record (a university's four skills).
void EncodeElement(uint32_t v, uint8_t* out) { ::h3::io::PutLe(out, v); }
void EncodeElement(int32_t v, uint8_t* out) { ::h3::io::PutLe(out, v); }
void EncodeElement(const std::array<uint8_t, 0x10>& v, uint8_t* out) { std::memcpy(out, v.data(), v.size()); }
template <class T>
constexpr int32_t kElementSize = int32_t(sizeof(T));
template <>
constexpr int32_t kElementSize<std::array<uint8_t, 0x10>> = 0x10;

// saveVector 0x4d2ae0 (0x4d2520) (4-byte elements) and 0x4d2b40 (0x4d2580) (16-byte elements): the count as a word,
// then begin (NULL for a vector without a buffer) with (short)count · size bytes. The elements are encoded field by
// field. 1 written, 0 a failed write. A word of 0x8000..0xffff (count mod 0x10000: a hacked map's 32768 whirlpools,
// gates or universities) makes the byte count negative: the original hands it to gzwrite as some 4 GB read from the
// vector's buffer, past its end (an access violation): kNotReproduced (GF-IO-19).
template <class T>
int SaveVector(SaveFile& f, const std::vector<T>& v, bool hasBuffer) {
    const size_t count = v.size();
    if (Short(Dword(f, uint32_t(count), 2), 2)) return 0;
    constexpr int32_t elem = kElementSize<T>;
    const int32_t n = int32_t(int16_t(count)) * elem;
    if (n < 0) return kNotReproduced;
    if (count && n > 0) {
        std::vector<uint8_t> bytes(static_cast<size_t>(n));
        for (int32_t i = 0; i < n / elem; ++i) EncodeElement(v[size_t(i)], bytes.data() + size_t(i) * elem);
        return Short(f.Write(bytes.data(), n), uint32_t(n)) ? 0 : 1;
    }
    const void* begin = count ? static_cast<const void*>(v.data()) : (hasBuffer ? &count : nullptr);
    return Short(f.Write(begin, n), uint32_t(n)) ? 0 : 1;
}

// saveObjectVector 0x4d2ba0 (0x4d25e0): the creature banks. 1, 0 (a failed write) or kNotReproduced (a bank's
// artifact list of 0x8000.. entries, SaveVector).
int SaveCreatureBanks(SaveFile& f, const std::vector<CreatureBank>& banks) {
    if (Short(Dword(f, uint32_t(banks.size()), 2), 2)) return 0;
    const int16_t count = int16_t(banks.size());
    for (int32_t i = 0; i < count; ++i) {
        const CreatureBank& b = banks[size_t(i)];
        f.Write(b.raw.data(), 0x38);
        f.Write(b.raw.data() + 0x38, 0x1c);
        f.Write(b.raw.data() + 0x54, 4);
        f.Write(b.raw.data() + 0x58, 1);
        const int r = SaveVector(f, b.list, b.hasBuffer);
        if (r != 1) return r;
    }
    return 1;
}

// type_event_record::save GOG 0x49a600: the player byte (its result is not checked by the classes' saves).
void SaveRecordBase(SaveFile& f, const EventRecord& e) { f.Write(e.raw.data() + 0x04, 1); }

// The records' save (vtable +0x0c); kNotReproduced for an unknown type.
int SaveRecord(SaveFile& f, const EventRecord& e) {
    const uint8_t* r = e.raw.data();
    switch (e.type) {
    case kRecordMoveHero:
    case kRecordTeleport:  // 0x49a350 (0x49a530)
        if (e.heroNull) return kNotReproduced;  // the original reads the NULL hero's id (an access violation)
        SaveRecordBase(f, e);
        Dword(f, uint32_t(e.hero));
        f.Write(r + 0x11, 1);
        f.Write(r + 0x0c, 4);
        return f.Write(r + 0x12, 4) == 4;
    case kRecordClaimMine:
    case kRecordClaimTown:  // 0x49a700 (0x49a8c0)
        SaveRecordBase(f, e);
        f.Write(r + 0x08, 4);
        f.Write(r + 0x0d, 1);
        return f.Write(r + 0x0c, 1) == 1;
    case kRecordHideBoat:  // 0x49aa00 (0x49aba0)
    case kRecordShowBoat:  // 0x49abb0 (0x49ad40)
        SaveRecordBase(f, e);
        if (Byte(f, e.boat) == 1) {
            Byte(f, r[0x0d]);
            Byte(f, r[0x0c]);
            Word(f, uint16_t(r[0x14] | r[0x15] << 8));
            Word(f, uint16_t(r[0x10] | r[0x11] << 8));
        } else if (e.type == kRecordHideBoat) {
            return 0;
        }
        if (e.type == kRecordHideBoat) return 1;
        f.Write(r + 0x18, 4);
        return f.Write(r + 0x1c, 4) == 4;
    case kRecordErase:  // 0x49ae60 (0x49afb0)
        SaveRecordBase(f, e);
        f.Write(r + 0x08, 4);
        f.Write(r + 0x0c, 4);
        f.Write(r + 0x10, 4);
        return f.Write(r + 0x14, 4) == 4;
    case kRecordHideHero:  // 0x49b150 (0x49b290)
    case kRecordShowHero:  // 0x49b3c0 (0x49b4f0)
    {
        if (e.heroNull) return kNotReproduced;  // the original reads the NULL hero's id (an access violation)
        SaveRecordBase(f, e);
        Dword(f, uint32_t(e.hero));
        f.Write(r + 0x0c, 1);
        const uint8_t b = r[0x0e] != 0 ? uint8_t(r[0x0d] | 0x40) : r[0x0d];
        const int32_t w = Byte(f, b);
        if (e.type == kRecordHideHero) return w == 1;
        f.Write(r + 0x10, 4);
        f.Write(r + 0x14, 4);
        f.Write(r + 0x18, 1);
        return f.Write(r + 0x19, 1) == 1;
    }
    case kRecordPlayerDeath:  // 0x49b6e0 (0x49b820)
        SaveRecordBase(f, e);
        return f.Write(r + 0x08, 1) == 1;
    case kRecordShroud: {  // 0x49ba60 (0x49bb90)
        Byte(f, e.shroud.player);
        Dword(f, uint32_t(e.shroud.entries.size()), 2);
        const int16_t n = int16_t(e.shroud.entries.size());
        // SoD_SP's direct write 0x49baa2 (`jle` -> `je`): a word count >= 0x8000 enters the loop, whose movsx exit
        // test then ends it after one change.
        const int32_t written = mod::SodSpLoaded() && n < 0 ? 1 : n;
        for (int32_t i = 0; i < written; ++i) {
            const map::ShroudEntry& x = e.shroud.entries[size_t(i)];
            uint8_t v[rec::kShroudEntrySize];
            rec::EncodeShroudEntry(x, v);
            f.Write(v, 8);
        }
        return 1;
    }
    default: return kNotReproduced;
    }
}

// game::saveRecordedEvents GOG 0x49dc60: the count (4 bytes, unchecked), then per record its type and its save. true,
// false (a record's save failed) or kNotReproduced.
int SaveRecords(SaveFile& f, const std::vector<EventRecord>& records) {
    const int32_t n = int32_t(records.size());
    Dword(f, uint32_t(n));
    for (int32_t i = 0; i < n; ++i) {
        const EventRecord& e = records[size_t(i)];
        if (e.type < kRecordMoveHero || e.type > kRecordShroud) return kNotReproduced;
        Byte(f, EventRecordType(e));
        const int r = SaveRecord(f, e);
        if (r == kNotReproduced) return kNotReproduced;
        if (r == 0) return 0;
    }
    return 1;
}

}  // namespace

int SaveEventRecord(SaveFile& f, const EventRecord& e) { return SaveRecord(f, e); }

// type_event_record::~type_event_record GOG 0x49abe0 (every record class keeps it): nothing to free (the shroud's
// changes are its own vector).
EventRecord::~EventRecord() {}

namespace {
EventRecord NewRecordOf(uint8_t type) {
    EventRecord e;
    e.type = type;
    return e;
}
// The creators of g_recordCreators (0x6776b0), in type order: each `new` its class.
// type_record_move_hero::create GOG 0x49a650.
EventRecord CreateMoveHeroRecord() { return NewRecordOf(kRecordMoveHero); }
// type_record_teleport::create GOG 0x49a980.
EventRecord CreateTeleportRecord() { return NewRecordOf(kRecordTeleport); }
// type_record_claim_mine::create GOG 0x49aa40.
EventRecord CreateClaimMineRecord() { return NewRecordOf(kRecordClaimMine); }
// type_record_claim_town::create GOG 0x49abf0.
EventRecord CreateClaimTownRecord() { return NewRecordOf(kRecordClaimTown); }
// type_record_hide_boat::create GOG 0x49acc0.
EventRecord CreateHideBoatRecord() { return NewRecordOf(kRecordHideBoat); }
// type_record_show_boat::create GOG 0x49af00.
EventRecord CreateShowBoatRecord() { return NewRecordOf(kRecordShowBoat); }
// type_record_erase::create GOG 0x49b150.
EventRecord CreateEraseRecord() { return NewRecordOf(kRecordErase); }
// type_record_hide_hero::create GOG 0x49b400.
EventRecord CreateHideHeroRecord() { return NewRecordOf(kRecordHideHero); }
// type_record_show_hero::create GOG 0x49b6a0.
EventRecord CreateShowHeroRecord() { return NewRecordOf(kRecordShowHero); }
// type_record_player_death::create GOG 0x49ba00.
EventRecord CreatePlayerDeathRecord() { return NewRecordOf(kRecordPlayerDeath); }
// type_record_shroud::create GOG 0x49bc30: the record and its empty change vector.
EventRecord CreateShroudRecord() { return NewRecordOf(kRecordShroud); }

// The getType of each class (vtable +4).
// type_record_move_hero::getType GOG 0x49a680.
uint8_t MoveHeroRecordType() { return kRecordMoveHero; }
// type_record_teleport::getType GOG 0x49a9b0.
uint8_t TeleportRecordType() { return kRecordTeleport; }
// type_record_hide_boat::getType GOG 0x49acf0.
uint8_t HideBoatRecordType() { return kRecordHideBoat; }
// type_record_show_boat::getType GOG 0x49af30.
uint8_t ShowBoatRecordType() { return kRecordShowBoat; }
// type_record_erase::getType GOG 0x49b180.
uint8_t EraseRecordType() { return kRecordErase; }
// type_record_player_death::getType GOG 0x49ba30.
uint8_t PlayerDeathRecordType() { return kRecordPlayerDeath; }
// type_record_shroud::getType GOG 0x49bc80.
uint8_t ShroudRecordType() { return kRecordShroud; }
}  // namespace

EventRecord CreateEventRecord(uint8_t type) {
    using Creator = EventRecord (*)();
    static const Creator kCreators[kRecordShroud + 1] = {nullptr,
                                          CreateMoveHeroRecord,
                                          CreateTeleportRecord,
                                          CreateClaimMineRecord,
                                          CreateClaimTownRecord,
                                          CreateHideBoatRecord,
                                          CreateShowBoatRecord,
                                          CreateEraseRecord,
                                          CreateHideHeroRecord,
                                          CreateShowHeroRecord,
                                          CreatePlayerDeathRecord,
                                          CreateShroudRecord};
    return type >= kRecordMoveHero && type <= kRecordShroud ? kCreators[type]() : EventRecord{};
}

uint8_t EventRecordType(const EventRecord& e) {
    switch (e.type) {
    case kRecordMoveHero: return MoveHeroRecordType();
    case kRecordTeleport: return TeleportRecordType();
    case kRecordHideBoat: return HideBoatRecordType();
    case kRecordShowBoat: return ShowBoatRecordType();
    case kRecordErase: return EraseRecordType();
    case kRecordPlayerDeath: return PlayerDeathRecordType();
    case kRecordShroud: return ShroudRecordType();
    default: return e.type;  // the claim and hero records' getType (inline in their headers)
    }
}

int SaveGame(const SaveGameState& s, SaveFile& f) {
    // ENG 0x4be0b0 (0x4be1b0).
    mod::SodSpBeginSave();  // SoD_SP's game::save hook draws its own rand (the HD stand seeds it: sodsp_state.h)
    if (!mod::SodSpLoaded()) return SaveGameData(s, f);
    // SoD_SP's HiHook on game::save (0x4be0b0): its event and the format decided on the game before the save. The
    // image edits the live game (the event stays appended, mapInfo keeps 0x1f); a later save drops and appends the
    // event again, so a copy writes the same bytes.
    SaveGameState t = s;
    SodSpPrepareSave(t, mod::SodSpSessionState());
    return SaveGameData(t, f);
}

int SaveGameData(const SaveGameState& s, SaveFile& f) {
    // Inlined here: NewSMapHeader::NewSMapHeader GOG 0x45a7a0 (game::save's local SavedGameHeader before its reset)
    int r = SaveSavedGameHeader(f, s);
    if (r == kNotReproduced) return r;
    if (r < 0) return -1;
    Byte(f, s.g69955c);
    f.Write(s.scenario.artifactBanned.data(), game::kArtifactCount);
    f.Write(s.randomArtifacts.data(), game::kArtifactCount);
    f.Write(s.scenario.bannedSkills.data(), game::kSecondarySkillCount);
    r = SaveRumours(f, s);
    if (r == kNotReproduced) return r;
    if (r < 0) return -1;
    // The black markets: the count's low byte, then MOVSX(count)·0x1c bytes from begin.
    const int8_t markets = int8_t(s.blackMarkets.size());
    if (Short(Byte(f, uint8_t(markets)), 1)) return -1;
    if (markets < 0) return kNotReproduced;  // a negative length
    // The markets' RAW records (0x1c bytes each) copied one by one into the block.
    std::vector<uint8_t> marketBytes(size_t(markets) * 0x1c);
    for (int32_t i = 0; i < markets; ++i)
        std::memcpy(marketBytes.data() + size_t(i) * 0x1c, s.blackMarkets[size_t(i)].data(), 0x1c);
    const void* begin = s.blackMarkets.empty() ? (s.extras.blackMarketsBuffer ? &markets : nullptr)
                                               : static_cast<const void*>(marketBytes.data());
    if (Short(f.Write(begin, markets * 0x1c), uint32_t(markets * 0x1c))) return -1;
    r = SaveFullMap(f, s.map, s.extras, s.mapInfo.Size(), s.mapInfo.U8(0x1c));
    if (r == kNotReproduced) return r;
    if (r < 0) return -1;
    r = SaveSignPool(f, s.map.objects.signs, s.sodSpCounts);
    if (r == kNotReproduced) return r;
    if (r < 0) return -1;
    if (SaveMinePool(f, s.map.objects.mines, s.sodSpCounts) < 0) return -1;
    const std::vector<map::Dwelling>& dw = s.map.objects.dwellings;
    if (Short(Dword(f, uint32_t(dw.size()), 2), 2)) return -1;
    for (int32_t i = 0; i < int16_t(dw.size()); ++i)
        if (!SaveGenerator(f, dw[size_t(i)])) return -1;
    if (SaveGarrisonPool(f, s.map.objects.garrisons, s.sodSpCounts) < 0) return -1;
    if (SaveBoatPool(f, s.map.objects.boats, s.extras.boatPositionBits) < 0) return -1;
    if (Short(Byte(f, s.obeliskCount), 1)) return -1;
    if (Short(f.Write(s.obeliskVisited.data(), 0x30), 0x30)) return -1;
    for (const PlayerRecord& p : s.players)
        if (SavePlayer(f, p) < 0) return -1;
    if (Short(Byte(f, uint8_t(s.towns.size())), 1)) return -1;
    for (const game::TownState& t : s.towns)
        if (SaveTown(f, t) < 0) return -1;
    if (s.heroes.size() != size_t(game::kHeroCount)) return kNotReproduced;
    for (const game::HeroState& h : s.heroes)
        if (SaveHero(f, h) < 0) return -1;
    if (Short(f.Write(s.scenario.heroOwner.data(), game::kHeroCount), game::kHeroCount)) return -1;
    for (int32_t v : s.scenario.heroMayBeHiredBy) Byte(f, uint8_t(v));
    if (Short(Byte(f, s.f1f4d4), 1)) return -1;
    if (Short(Byte(f, s.f1f634), 1)) return -1;
    if (Short(Word(f, uint16_t(s.grail.x)), 2)) return -1;
    if (Short(Word(f, uint16_t(s.grail.y)), 2)) return -1;
    if (Short(Byte(f, s.grail.z), 1)) return -1;
    if (Short(Byte(f, s.grail.radius), 1)) return -1;
    if (Short(Byte(f, s.grail.present), 1)) return -1;
    if (Short(Byte(f, uint8_t(s.mapKind)), 1)) return -1;
    if (Short(Byte(f, s.cheater), 1)) return -1;
    for (uint16_t d : {s.date.day, s.date.week, s.date.month})
        if (Short(Word(f, d), 2)) return -1;
    if (Short(f.Write(s.f1f644.data(), 0x20), 8)) return -1;  // the original checks 8 of the 32 bytes
    if (Short(rec::WriteInts(f, s.artifactMerchant), 0x1c)) return -1;
    if (Short(f.Write(s.visited.data(), 0x20), 0x20)) return -1;
    if (Short(f.Write(s.keymasters.data(), 8), 8)) return -1;
    if (Short(f.Write(s.cartographers.data(), 6), 6)) return -1;
    if (Short(f.Write(s.f4e372.data(), 3), 3)) return -1;
    if (Short(Dword(f, 0), 4)) return -1;
    // pH3TileVision: (underground + 1)·width·height·2 bytes (the underground flag of pH3Main's NewfullMap).
    const uint32_t vision = uint32_t((s.map.body.underground + 1) * s.scenario.mapWidth * s.scenario.mapHeight * 2);
    if (vision > s.map.body.tileVision.size()) return kNotReproduced;
    if (Short(f.Write(s.map.body.tileVision.data(), int32_t(vision)), vision)) return -1;
    for (size_t i = 0; i < 8; ++i) {
        r = SaveVector(f, s.monolithsTwoWay[i], s.extras.monolithsTwoWayBuffer[i]);
        if (r == kNotReproduced) return r;
        if (!r) return -1;
    }
    for (size_t i = 0; i < 8; ++i) {
        r = SaveVector(f, s.monolithsOneWay[i], s.extras.monolithsOneWayBuffer[i]);
        if (r == kNotReproduced) return r;
        if (!r) return -1;
    }
    // The rest's results are not checked.
    if (SaveVector(f, s.whirlpools, s.extras.whirlpoolsBuffer) == kNotReproduced ||
        SaveVector(f, s.gates.positions, s.extras.gatePositionsBuffer) == kNotReproduced ||
        SaveVector(f, s.gates.exits, s.extras.gateExitsBuffer) == kNotReproduced ||
        SaveVector(f, s.universities, s.extras.universitiesBuffer) == kNotReproduced ||
        SaveCreatureBanks(f, s.creatureBanks) == kNotReproduced)
        return kNotReproduced;
    r = SaveRecords(f, s.records);
    if (r == kNotReproduced) return r;
    if (!r) return -1;
    if (!s.hdTail.empty()) f.Write(s.hdTail.data(), int32_t(s.hdTail.size()));  // HD+'s block (see hdTail)
    return 0;
}

bool ReserveRecords(RecordStorage& st, int32_t n) {
    const uint32_t capacity = st.block ? uint32_t(st.capacity) : 0;  // capacity(): SAR, then JAE (unsigned)
    if (capacity >= uint32_t(n)) return true;
    // _Allocate: a negative count allocates nothing (operator new(0)); SHL 2 wraps.
    const uint32_t bytes = n < 0 ? 0 : uint32_t(n) << 2;
    if (bytes > map::kHostBlockLimit) return false;
    st.block = true;
    st.room = bytes ? int32_t(bytes >> 2) : kEmptyRecordBlockRoom;
    st.capacity = int32_t(uint32_t(n) << 2) >> 2;  // _End = _First + n * 4 (LEA wraps), read back with SAR
    return true;
}

bool PushRecord(RecordStorage& st, uint32_t size) {
    // (_End - _Last) >> 2: without a block both pointers are NULL.
    const int32_t left = st.block ? int32_t((uint32_t(st.capacity) << 2) - (size << 2)) >> 2 : 0;
    if (uint32_t(left) >= 1) return int64_t(size) < int64_t(st.room);
    // The growth: size + max(size, 1) (insert's count is 1).
    const uint32_t grown = size + (st.block && size > 1 ? size : 1);
    if (uint64_t(grown) * 4 > map::kHostBlockLimit) return false;
    st.block = true;
    st.capacity = st.room = int32_t(grown);
    return true;
}

}  // namespace h3::save

#include "h3/map/newmap_heroes.h"

#include <climits>
#include <cstring>
#include <optional>

#include "h3/core/crt.h"
#include "h3/core/refusal.h"
#include "h3/game/player_did.h"
#include "h3/game/town_past.h"
#include "h3/game/town_data.h"
#include "h3/mod/options.h"
#include "h3/mod/hd_sod.h"
#include "h3/mod/sodsp_movement.h"
#include "h3/map/map_ids.h"
#include "h3/map/overlaid_player.h"  // player_field
#include "h3/map/player_record.h"

namespace h3::map {

namespace {

using game::HeroArtifact;
using game::HeroState;
using game::kHeroCount;

using content::Raw;

constexpr int32_t kTownObject = Raw(content::ObjectType::Town);
constexpr uint16_t kEntranceFlag = 0x1000;
constexpr int kEntranceBit = 12;
constexpr int kSpellbookArtifact = Raw(content::ArtifactId::Spellbook);
constexpr int kSpellScrollArtifact = Raw(content::ArtifactId::SpellScroll);
constexpr int kSpellbookSlot = 17;  // HeroState::bodyArtifacts: the spellbook's slot
constexpr int64_t kHeroRecordSize = int64_t(game::kHeroStateSize);
constexpr int64_t kHeroBodyArtifacts = 0x12d;  // HeroState::bodyArtifacts (8 bytes a slot, the id first)
constexpr int64_t kGamePlayerRecords = 0x20ad0;  // game -> playerData[8]
constexpr int64_t kVcStringBytes = 16;     // a VC6 std::string (the biographies)
constexpr int64_t kArtifactSlotBytes = 8;  // HeroState::bodyArtifacts: the id and its extra
constexpr int64_t kHeroSecSkills = 0xc9, kHeroLearnedSpells = 0x3ea, kHeroAvailableSpells = 0x430;  // HeroState
constexpr int kWisdom = Raw(content::SecondarySkill::Wisdom);
constexpr int kKnowledge = Raw(content::PrimarySkill::Knowledge);
constexpr int kMageGuild1 = Raw(content::BuildingId::MageGuild1);
constexpr int kGrailBuilding = Raw(content::BuildingId::Grail);
constexpr int32_t kConflux = Raw(content::TownType::Conflux);
constexpr int kTitansLightningBolt = Raw(content::SpellId::TitansLightningBolt);
constexpr int kCampaign8Hero = Raw(content::HeroId::Mutare);  // 151

uint16_t U16(const uint8_t* p) { return uint16_t(p[0] | p[1] << 8); }
int32_t I32(const uint8_t* p) {
    int32_t v;
    std::memcpy(&v, p, 4);
    return v;
}

// The bitfields of a position word (SHL/SAR on 16 bits): x or y in bits 0..9, z in bits 10..13, all signed.
int16_t Low10(uint32_t w) { return int16_t(int16_t(uint16_t(w << 6)) >> 6); }
int16_t Z4(uint32_t w) { return int16_t(int16_t(uint16_t(w << 2)) >> 12); }

// The packed position of type_obscuring_object / the records: x in bits 0..9, y in 16..25, z in 26..29.
uint32_t Pack(int16_t x, int16_t y, int16_t z) {
    return (uint32_t(uint16_t(x)) & kPointCoordMask) | (uint32_t(uint16_t(y)) & kPointCoordMask) << kPointYShift |
           (uint32_t(uint16_t(z)) & kPointZMask) << kPointZShift;
}

// hero::giveSS 0x4e22d0 (0x4e2970) with a skill past 0..27 (a hacked hero setup): the same reads and writes on the
// record's bytes. The level (+0xC9 + skill) and the order (+0xE5 + skill) then land on the neighbouring fields (a
// signed byte keeps both inside the record, clear of the biography), so every value is re-read as the code does: the
// count (+0x101) after the level is written, the level after the count.
void GiveSecondarySkillBytes(HeroState& h, int32_t skill, int8_t increase) {
    uint8_t b[game::kHeroStateSize] = {};
    game::HeroToBytes(h, b);
    uint8_t* level = b + 0xc9 + skill;
    const int8_t old = int8_t(*level);
    if (old < 1) {
        if (I32(b + 0x101) < game::kMaxSecondarySkills) {
            *level = uint8_t(increase);
            b[0xe5 + skill] = uint8_t(b[0x101] + 1);
            const uint32_t count = uint32_t(I32(b + 0x101)) + 1;
            std::memcpy(b + 0x101, &count, 4);
        }
    } else {
        *level = uint8_t(old + increase);
    }
    if (int8_t(*level) > game::kSkillMasteryCount) *level = game::kSkillMasteryCount;
    game::HeroFromBytes(b, h);
}

// A cell by position bitfields; nullptr outside the array (the original reads outside the cells).
MapCell* CellAt(MapBody& body, int32_t x, int32_t y, int32_t z) {
    const int64_t index = (int64_t(z) * body.size + y) * body.size + x;
    if (index < 0 || uint64_t(index) >= body.cells.size()) return nullptr;
    return &body.cells[size_t(index)];
}

// A byte of the hero setups the skill list reads; nullopt past the 156 setups or inside a biography string.
std::optional<uint8_t> SetupByte(const ScenarioState& s, size_t at) {
    if (at >= s.heroSetups.size()) return std::nullopt;
    const size_t in = at % kHeroSetupSize;
    if (in >= kBiographyOffset && in < kBiographyOffset + kVcStringBytes) return std::nullopt;
    return s.heroSetups[at];
}

bool Campaign8Map3(const game::HeroWorld& w) { return w.campaign && w.bigCampaignIndex == 8 && w.campaignMapIndex == 3; }

// The experience of hero 151's (Mutare's) level + 5 (campaign 8, map 3).
std::optional<int32_t> Campaign8Experience(const HeroPlacement& c) {
    if (c.heroes->size() <= size_t(kCampaign8Hero)) return std::nullopt;
    return game::ExperienceForLevel(int32_t((*c.heroes)[kCampaign8Hero].level) + 5, *c.level.constants);
}

// The player's hero list (+0x08, indexed by the signed count +0x01). A ninth hero of one colour (a plain map can have
// it) writes the record's next fields - the tavern slots +0x28, +0x2c, +0x30, the AI type, the puzzle, the town count
// and the town ids - (ADV-F10a, map::RecordAppend through the registered record sink). false: not held (no sink, or
// the shipyards' vector reached). A twelfth hero's id lands on the AI type (+0x34), which getMobility reads for the
// next heroes (the aggressive computer's +50): the world's copy follows the record (c.liveWorld).
bool AppendHero(HeroPlacement& c, int32_t player, int32_t id) {
    PlayerState& p = (*c.players)[size_t(player)];
    if (p.heroCount < 0 || size_t(p.heroCount) >= p.heroes.size()) {
        if (!RecordAppend(player, kRecordHeroList, 4, p.heroCount, player_field::kHeroCount, id)) return false;
        if (c.liveWorld) c.liveWorld->players[size_t(player)].aiType = p.aiType;
        return true;
    }
    p.heroes[size_t(p.heroCount)] = id;
    ++p.heroCount;
    return true;
}

}  // namespace

int InitializeHeroFromSetup(HeroState& h, int setup, HeroPlacement& c) {
    const ScenarioState& s = *c.scenario;
    const uint8_t* e = s.Setup(setup);
    const game::HeroTables& t = *c.level.tables;
    const game::HeroWorld& w = *c.world;
    h.number = uint32_t(I32(e + 0x08));
    h.x = Low10(U16(e + 0x301));
    h.y = Low10(U16(e + 0x303));
    h.z = Z4(U16(e + 0x303));
    h.owner = int8_t(e[0x00]);
    h.id = I32(e + 0x04);
    if (h.id < 0 || size_t(h.id) >= t.heroes->size()) return kNotReproduced;
    h.heroClass = (*t.heroes)[size_t(h.id)].heroClass;
    h.patrolRadius = int8_t(e[0x305]);
    if (h.patrolRadius < 0) {
        h.patrolY = 0xff;
        h.patrolX = 0xff;
    } else {
        h.patrolX = uint8_t(h.x);
        h.patrolY = uint8_t(h.y);
    }
    if (e[0x0c]) {  // strncpy(name, setup name, 13), then name[12] = 0
        const char* src = reinterpret_cast<const char*>(e + 0x0d);
        size_t len = 0;
        while (len < sizeof h.name && src[len] != '\0') ++len;
        for (size_t k = 0; k < sizeof h.name; ++k) h.name[k] = k < len ? src[k] : '\0';
        h.name[12] = '\0';
    }
    if (e[0x20]) h.picture = e[0x21];
    if (e[0x32c])
        for (int k = 0; k < game::kPrimarySkillCount; ++k) h.primarySkill[k] = int8_t(e[0x32d + k]);
    if (e[0x22]) {
        std::memset(h.secSkill, 0, sizeof h.secSkill);
        std::memset(h.secSkillPosition, 0, sizeof h.secSkillPosition);
        h.secSkillCount = 0;
        const int32_t count = I32(e + 0x24);
        const size_t base = size_t(setup) * kHeroSetupSize;
        for (int32_t i = 0; i < count; ++i) {  // do-while under count > 0; the count is re-read (it does not change)
            const std::optional<uint8_t> skill = SetupByte(s, base + 0x28 + size_t(i));
            const std::optional<uint8_t> level = SetupByte(s, base + 0x30 + size_t(i));
            if (!skill || !level) return kNotReproduced;
            const int32_t id = int8_t(*skill);
            if (id < 0 || id >= game::kSecondarySkillCount)
                GiveSecondarySkillBytes(h, id, int8_t(*level));  // giveSS writes outside the skills
            else
                game::LearnSecondarySkill(h, id, int8_t(*level));
        }
    }
    if (e[0x38])
        for (int k = 0; k < game::kArmySlotCount; ++k) {
            const int16_t n = int16_t(U16(e + 0x58 + 2 * k));
            h.armyCounts[k] = n;
            h.armyTypes[k] = n < 1 ? -1 : I32(e + 0x3c + 4 * k);
        }
    if (e[0x31c]) {
        std::memset(h.learnedSpells, 0, sizeof h.learnedSpells);
        std::memset(h.availableSpells, 0, sizeof h.availableSpells);
        for (int i = 0; i < game::kHeroSpellCount; ++i)
            if ((e[0x320 + (i >> 3)] >> (i & 7)) & 1) game::AddSpell(h, i);
    }
    if (e[0x67]) {
        game::HeroTables recordTables = t;  // the game's hero records for the scroll writes (SP-24)
        if (c.heroes && &h >= c.heroes->data() && &h < c.heroes->data() + c.heroes->size()) recordTables.records = c.heroes;
        for (int slot = 0; slot < game::kArtifactSlotCount; ++slot)
            if (h.bodyArtifacts[slot].id != -1 && !game::RemoveArtifact(h, slot, recordTables)) return kNotReproduced;
        for (int slot = 0; slot < game::kArtifactSlotCount; ++slot) {
            const HeroArtifact art{I32(e + 0x68 + 8 * slot), I32(e + 0x6c + 8 * slot)};
            if (art.id == -1) continue;
            if (art.id < 0 || art.id >= game::kArtifactCount) return kNotReproduced;  // reads past the artifact table
            // SP-24: a scroll's spell past 0..69 is equipped; updateSpellList writes m_availableSpells[spell] unchecked,
            // a byte of this record or of another of the game's contiguous records (refused: a biography string or
            // outside the records).
            if (art.id == kSpellScrollArtifact && !game::ScrollSpellModelled(h, recordTables, art.extra))
                return kNotReproduced;
            game::EquipArtifact(h, art, slot, recordTables, w);
        }
        for (HeroArtifact& a : h.backpack) a = HeroArtifact{};
        for (int k = 0; k < game::kBackpackSize; ++k) {
            const HeroArtifact art{I32(e + 0x100 + 8 * k), I32(e + 0x104 + 8 * k)};
            if (art.id != -1 && game::AddToBackpack(h, art) < 0) return kNotReproduced;
        }
    }
    if (I32(e + 0x318) != -1) h.isFemale = I32(e + 0x318);
    if (e[0x306]) {
        h.customBio = 1;
        h.biography = s.biographies[size_t(setup)];
    }
    if (e[0x1a]) {
        h.experience = 0;
        int32_t amount = I32(e + 0x1c);
        if (Campaign8Map3(w)) {
            const std::optional<int32_t> xp = Campaign8Experience(c);
            if (!xp) return kNotReproduced;
            amount = *xp;
        }
        if (!game::GiveExperience(h, amount, true, c.level)) return kNotReproduced;
        if (!game::CheckLevel(h, c.level)) return kNotReproduced;
    }
    // Spell points: Knowledge (1..99) * 10 * the Intelligence power (hero::getIntelligencePower inlined: the same
    // instructions), truncated.
    const int8_t knowledge = h.primarySkill[kKnowledge];
    const int32_t k = knowledge > 99 ? 99 : (knowledge > 0 ? knowledge : 1);
    const std::optional<double> power = game::IntelligencePower(h, t);
    if (!power) return kNotReproduced;
    h.spellPoints = int16_t(Ftol(*power * double(float(k * 10))));
    // HD Mod's HD.Fix.Crit.RandHeroRandCreatures (HiHook on the getMobility call 0x4d91c0, handler HD_SOD 0x01034920):
    // a random creature code below -1 in the army (-2 - 2·level - upgraded) becomes the creature of that level of the
    // hero's town (the class / 2) in the town creature table.
    if (mod::Current().hd.fixRandHeroRandCreatures)
        for (int32_t& type : h.armyTypes) {
            if (type >= -1) continue;
            const int32_t v = int32_t(0u - uint32_t(type) - 2u);
            // The table read flat: a class past 17 reads g_dwellingType's .data after the rows (TH-Q1,
            // game::TownCreatureAt); past those, refused.
            const std::optional<int32_t> creature = game::TownCreatureAt(
                int32_t(uint32_t(h.heroClass) >> 1), (v % 2) * game::kDwellingLevelCount + v / 2);
            if (!creature) return kNotReproduced;
            type = *creature;
            mod::NoteChange("HD.Fix.Crit.RandHeroRandCreatures");
        }
    const std::optional<int32_t> mobility = game::CalcMaxMovement(h, t, w);  // getMobility(in a boat)
    if (!mobility) return kNotReproduced;
    h.movement = *mobility;
    h.maxMovement = *mobility;
    if (!mod::RecordAfterInitialize(h, *mobility, t, w)) return kNotReproduced;  // SoD_SP: 0x4d91c5
    return 0;
}

int ObscureHeroCell(HeroState& h, int32_t type, int32_t id, HeroPlacement& c) {
    if (h.isVisible) return 0;
    // Inlined here: type_obscuring_object::obscureCell GOG 0x4d75d0 (HERO, id: the cell's object saved under the hero)
    if (mod::HdCellOutside(h.x, h.y, h.z, *c.towns->body)) return 0;  // HD.SoD's guard 0x4d7840
    h.mixedPosition = Pack(h.x, h.y, h.z);
    h.isVisible = 1;
    MapCell* cell = CellAt(*c.towns->body, Low10(h.mixedPosition), Low10(h.mixedPosition >> 16), Z4(h.mixedPosition >> 16));
    if (!cell) return kNotReproduced;
    h.objectTypeUnder = cell->objectType;
    h.objectBelowFlag = uint8_t((cell->flags >> kEntranceBit) & 1);
    h.objectBelowSetup = cell->setup;
    cell->flags = uint16_t(cell->flags | kEntranceFlag);
    cell->objectType = type;
    cell->setup = uint32_t(id);
    if (h.objectTypeUnder == kTownObject && h.objectBelowFlag) {
        const int32_t town = int32_t(h.objectBelowSetup);
        std::vector<game::TownState>& towns = *c.towns->towns;
        if (town < 0 || size_t(town) >= towns.size()) return kNotReproduced;  // -1: NULL in the original
        towns[size_t(town)].visitingHero = id;
    }
    return 0;
}

int PlaceHero(int heroIndex, int32_t player, uint32_t position, bool flag, HeroPlacement& c) {
    HeroState& h = (*c.heroes)[size_t(heroIndex)];
    ShowHeroRecord r;  // game::recordShowHero(hero, player, position, 0)
    r.currentPlayer = c.towns->currentPlayer;
    r.hero = heroIndex;
    r.player = uint8_t(player);
    r.oldOwner = h.owner;
    r.position = position;
    r.oldPosition = Pack(h.x, h.y, h.z);
    r.unk18 = 0;
    r.inBoat = uint8_t((h.flags >> game::kHeroInBoatBit) & 1);
    if (c.playRecords && !c.playRecords->empty()) {
        PlayRecord p;
        p.kind = PlayRecord::kShowHero;
        p.player = r.currentPlayer;
        p.show = r;
        c.playRecords->push_back(std::move(p));
    } else {
        c.records->push_back(r);
    }
    if (player < 0 || player > game::kPlayerCount - 1) return kNotReproduced;  // playersInfo outside; bitset<8> throws
    if (!AppendHero(c, player, h.id)) return kNotReproduced;
    if (h.id < 0 || h.id >= kHeroCount) return kNotReproduced;
    c.scenario->heroOwner[size_t(h.id)] = uint8_t(player);
    if (mod::MarkHeroHired()) c.scenario->heroMayBeHiredBy[size_t(h.id)] |= int32_t(1u << player);  // SoD_SP: 0x4d7bf0
    h.owner = int8_t(player);
    h.x = Low10(position);
    h.unk47 = 2;
    h.z = Z4(position >> 16);
    h.y = Low10(position >> 16);
    if (flag) h.flags &= 0xfff9ffffu;
    return ObscureHeroCell(h, kHeroObject, h.id, c);
}

namespace {

// A game byte at game+off as the hacked-id reads of GiveTownSpells reach it: the hero records (HeroToBytes, not a
// biography), the hero setups (not a biography string) and the players' records (CurrentPlayerRecordSource). nullopt
// for any other memory.
std::optional<uint8_t> HackedHeroByte(const HeroPlacement& c, int64_t off) {
    constexpr int64_t kSetups = 0xa4, kPlayersEnd = kGamePlayerRecords + int64_t(kPlayerCount) * kPlayerRecordSize;
    const int64_t heroesEnd = int64_t(game::kGameHeroes) + int64_t(c.heroes->size()) * kHeroRecordSize;
    if (off >= game::kGameHeroes && off < heroesEnd) {
        const size_t i = size_t((off - game::kGameHeroes) / kHeroRecordSize);
        const uint32_t at = uint32_t((off - game::kGameHeroes) % kHeroRecordSize);
        if (at >= game::kHeroBiographyOffset && at < game::kHeroBiographyOffset + kVcStringBytes) return std::nullopt;
        uint8_t bytes[game::kHeroStateSize];
        game::HeroToBytes((*c.heroes)[i], bytes);
        return bytes[at];
    }
    if (c.scenario && off >= kSetups && off < kSetups + int64_t(c.scenario->heroSetups.size())) {
        const size_t at = size_t(off - kSetups);
        const size_t in = at % kHeroSetupSize;
        if (in >= kBiographyOffset && in < kBiographyOffset + kVcStringBytes) return std::nullopt;
        return c.scenario->heroSetups[at];
    }
    if (off >= kGamePlayerRecords && off < kPlayersEnd) {
        const int player = int((off - kGamePlayerRecords) / kPlayerRecordSize);
        PlayerRecordBytes record{};
        const PlayerRecordSource& source = CurrentPlayerRecordSource();
        if (!source || !source(player, record)) return std::nullopt;
        return record[size_t((off - kGamePlayerRecords) % kPlayerRecordSize)];
    }
    return std::nullopt;
}

// The write of such a byte: the hero records (through HeroFromBytes) and the setups; false for the players' records
// (read-only here) and any other memory.
bool SetHackedHeroByte(HeroPlacement& c, int64_t off, uint8_t v) {
    constexpr int64_t kSetups = 0xa4;
    const int64_t heroesEnd = int64_t(game::kGameHeroes) + int64_t(c.heroes->size()) * kHeroRecordSize;
    if (off >= game::kGameHeroes && off < heroesEnd) {
        const size_t i = size_t((off - game::kGameHeroes) / kHeroRecordSize);
        const uint32_t at = uint32_t((off - game::kGameHeroes) % kHeroRecordSize);
        if (at >= game::kHeroBiographyOffset && at < game::kHeroBiographyOffset + kVcStringBytes) return false;
        uint8_t bytes[game::kHeroStateSize];
        game::HeroToBytes((*c.heroes)[i], bytes);
        bytes[at] = v;
        game::HeroFromBytes(bytes, (*c.heroes)[i]);
        return true;
    }
    if (c.scenario && off >= kSetups && off < kSetups + int64_t(c.scenario->heroSetups.size())) {
        const size_t at = size_t(off - kSetups);
        const size_t in = at % kHeroSetupSize;
        if (in >= kBiographyOffset && in < kBiographyOffset + kVcStringBytes) return false;
        c.scenario->heroSetups[at] = v;
        return true;
    }
    return false;
}

// The spells giveSpells adds to a hero with a spellbook in a town with a mage guild (wisdom: its Wisdom level, read
// before the loops; add: hero::addSpell, false where the memory is not held).
template <class Add>
int GiveGuildSpells(const game::TownState& t, int wisdom, const std::vector<game::SpellInfo>& spells, bool rus, Add add) {
    if (t.type == kConflux && (t.builtIncluded & game::BuildingBit(kGrailBuilding))) {  // a Conflux with the grail
        if (spells.size() < size_t(game::kHeroSpellCount)) return kNotReproduced;
        for (int sp = 0; sp < game::kHeroSpellCount; ++sp) {
            if ((t.excludedSpells[sp >> 5] >> (sp & 31)) & 1) continue;
            if (!rus && !(spells[size_t(sp)].level < wisdom + 3 && sp != kTitansLightningBolt)) continue;
            if (!add(sp)) return kNotReproduced;
        }
        return 0;
    }
    for (int level = 0; level < wisdom + 2; ++level) {
        if (level > t.mageLevel) break;
        if (level >= game::kGuildLevelCount) return kNotReproduced;  // reads past the guild's spells
        for (int i = 0; i < int8_t(t.guildSpells[level]); ++i) {
            const int flat = level * game::kGuildSlotCount + i;
            if (flat >= game::kGuildLevelCount * game::kGuildSlotCount) return kNotReproduced;
            const int32_t sp = t.spells[flat / game::kGuildSlotCount][flat % game::kGuildSlotCount];
            if (sp < 0 || sp >= game::kHeroSpellCount) return kNotReproduced;  // writes outside the spell arrays
            if (!add(sp)) return kNotReproduced;
        }
    }
    return 0;
}

}  // namespace

int GiveTownSpells(const game::TownState& t, int hero, HeroPlacement& c) {
    if (hero == -1 && t.visitingHero == -1 && t.garrisonHero == -1) return 0;
    const game::Doing doing(game::Did::kGuildSpells);
    const int n = hero != -1 ? 1 : 2;
    const std::vector<game::SpellInfo>& spells = *c.towns->spells;
    for (int k = 0; k < n; ++k) {
        const int32_t id = hero != -1 ? hero : (k == 0 ? t.visitingHero : t.garrisonHero);
        if (id == -1) continue;
        // getHero(id) is &m_heroes[id] for any id but -1, unchecked (a hacked garrison or visiting id): the address
        // game+0x21620 + id*0x492 is 32-bit arithmetic, so an id whose product wraps onto a record (INT32_MIN: hero 0)
        // is that hero. Elsewhere isWieldingArtifact(spellbook) reads the slot's dword from the memory there (the hero
        // records, the setups, the players' records): no spellbook, or a spellbook without a mage guild, does nothing;
        // a spellbook in a town with a mage guild adds the spells to that memory (getSecondarySkill(Wisdom) +0xc9+7,
        // learned +0x3ea and available +0x430 bytes): emulated in the hero records and the setups; the players'
        // records (read-only here) and memory not held here are not reproduced.
        const int64_t rel = int32_t(uint32_t(id) * uint32_t(kHeroRecordSize));
        int32_t alias = id;
        if (id < 0 || size_t(id) >= c.heroes->size()) {
            if (rel >= 0 && rel % kHeroRecordSize == 0 && size_t(rel / kHeroRecordSize) < c.heroes->size()) {
                alias = int32_t(rel / kHeroRecordSize);
            } else {
                const int64_t at = game::kGameHeroes + rel + kHeroBodyArtifacts + kArtifactSlotBytes * kSpellbookSlot;
                uint32_t slot = 0;
                for (size_t byte = 0; byte < sizeof slot; ++byte) {
                    const std::optional<uint8_t> b = HackedHeroByte(c, at + int64_t(byte));
                    if (!b) return refusal::Note(__FILE__, __LINE__), kNotReproduced;
                    slot |= uint32_t(*b) << (CHAR_BIT * byte);
                }
                if (int32_t(slot) != kSpellbookArtifact || !(t.builtIncluded & game::BuildingBit(kMageGuild1))) continue;
                const int64_t base = game::kGameHeroes + rel;
                const std::optional<uint8_t> w = HackedHeroByte(c, base + kHeroSecSkills + kWisdom);
                if (!w) return refusal::Note(__FILE__, __LINE__), kNotReproduced;
                const int wisdom = int8_t(*w);
                auto add = [&](int sp) {
                    return SetHackedHeroByte(c, base + kHeroLearnedSpells + sp, 1) &&
                           SetHackedHeroByte(c, base + kHeroAvailableSpells + sp, 1);
                };
                const int r = GiveGuildSpells(t, wisdom, spells, c.rus, add);
                if (r != 0) return refusal::Note(__FILE__, __LINE__), r;
                continue;
            }
        }
        HeroState& h = (*c.heroes)[size_t(alias)];
        // Inlined here: hero::isWieldingArtifact GOG 0x4d91f0 (its spellbook arm: the spellbook slot holds the spellbook)
        if (h.bodyArtifacts[kSpellbookSlot].id != kSpellbookArtifact) continue;  // isWieldingArtifact(0)
        if (!(t.builtIncluded & game::BuildingBit(kMageGuild1))) continue;     // no mage guild
        const int r = GiveGuildSpells(t, h.secSkill[kWisdom], spells, c.rus, [&h](int sp) {
            game::AddSpell(h, sp);
            return true;
        });
        if (r != 0) return r;
    }
    return 0;
}


std::function<void(const HeroState&)> NewMapLook(const game::HeroTables* tables, const game::HeroLevelConstants* constants,
                                                TownWorld& towns, PlayRecordList* records) {
    return [tables, constants, &towns, records](const HeroState& h) {
        if (!tables || !constants) return;
        const std::optional<int32_t> radius = game::ScoutingRadius(h, *tables, *constants);
        if (!radius) return;
        TownWorld w = towns;
        w.playRecords = records;
        SetVisibility(h.x, h.y, h.z, h.owner, *radius, false, w);
    };
}

int ProcessOnMapHeroes(HeroPlacement& c) {
    const game::HeroLook look(NewMapLook(c.level.tables, c.level.constants, *c.towns, c.playRecords));
    ScenarioState& s = *c.scenario;
    for (int i = 0; i < kHeroCount; ++i) {
        uint8_t* e = s.Setup(i);
        const uint16_t xw = U16(e + 0x301);
        const bool onMap = int16_t(uint16_t(xw << 6)) >= 0;
        const int32_t heroId = I32(e + 0x04);
        if (onMap) {
            // The cell left of the position (x - 1): a hero there in front of a town entrance moves onto it.
            const uint16_t yw = U16(e + 0x303);
            const uint16_t left = uint16_t((xw & ~uint32_t(kPointCoordMask)) | ((xw - 1u) & uint32_t(kPointCoordMask)));
            const MapBody& body = *c.towns->body;
            const int64_t index = (int64_t(Z4(yw)) * body.size + Low10(yw)) * body.size + Low10(left);
            const MapCell* cell = CellAt(*c.towns->body, Low10(left), Low10(yw), Z4(yw));
            // A hero at (0, 0, 0) reads the cell before the array: its type (+0x1e) is the dword 8 bytes before the
            // cells, the heap block's header, which Windows encodes with the heap's random key: never a town (the
            // chance is 2^-32). Further outside, the read lands in other heap blocks.
            if (!cell && index != -1) return kNotReproduced;
            if (cell && cell->objectType == kTownObject && (cell->flags & kEntranceFlag)) {
                if (heroId < 0 || heroId >= kHeroCount) return kNotReproduced;
                if (s.heroOwner[size_t(heroId)] != kPrisonOwner) {
                    e[0x301] = uint8_t(left);
                    e[0x302] = uint8_t(left >> 8);
                }
            }
        }
        if (heroId < 0 || size_t(heroId) >= c.heroes->size() || heroId >= kHeroCount) return kNotReproduced;  // NULL
        HeroState& h = (*c.heroes)[size_t(heroId)];
        if (InitializeHeroFromSetup(h, i, c) == kNotReproduced) return kNotReproduced;
        if (!onMap || s.heroOwner[size_t(heroId)] == kPrisonOwner) continue;
        if (h.owner < 0 || h.owner > game::kPlayerCount - 1) return kNotReproduced;  // playersInfo outside
        if (!AppendHero(c, h.owner, h.id)) return kNotReproduced;
        if (ObscureHeroCell(h, kHeroObject, h.id, c) == kNotReproduced) return kNotReproduced;
        const std::optional<int32_t> radius = game::ScoutingRadius(h, *c.level.tables, *c.level.constants);
        if (!radius) return kNotReproduced;
        if (!SetVisibility(h.x, h.y, h.z, h.owner, *radius, true, *c.towns)) return kNotReproduced;
    }
    return 0;
}

int CreateTownHeroes(HeroPlacement& c) {
    const game::HeroLook look(NewMapLook(c.level.tables, c.level.constants, *c.towns, c.playRecords));
    const MapHeader& header = *c.header;
    std::vector<game::TownState>& towns = *c.towns->towns;
    for (int p = 0; p < game::kPlayerCount; ++p) {
        const size_t slot = kSlotOffset + size_t(p) * kSlotSize;
        if (!header.U8(slot + 0x0b)) continue;  // no hero is generated
        const uint16_t xw = header.U16(slot + 0x14), yw = header.U16(slot + 0x16);
        const int16_t tx = Low10(xw), ty = Low10(yw), tz = Z4(yw);
        game::TownState* town = nullptr;
        for (game::TownState& t : towns)
            if (uint16_t(t.x) == uint16_t(tx) && uint16_t(t.y) == uint16_t(ty) && uint16_t(t.z) == uint16_t(tz)) {
                town = &t;
                break;
            }
        int32_t hero;
        if (!c.chosenHeroes || !c.world->players[size_t(p)].isHuman || (*c.chosenHeroes)[size_t(p)] == -1) {
            // getStartingHeroId reads the heroes' class field (+0x30).
            for (int i = 0; i < kHeroCount && size_t(i) < c.heroes->size(); ++i)
                c.start->heroClasses[size_t(i)] = (*c.heroes)[size_t(i)].heroClass;
            hero = StartingHeroId(*c.scenario, *c.start, c.start->townType[size_t(p)], p, *c.level.rng);
            if (hero == -1) return kNotReproduced;
        } else {
            hero = (*c.chosenHeroes)[size_t(p)];
        }
        if (c.start->heroMaybe[size_t(p)] == -1) c.start->heroMaybe[size_t(p)] = hero;
        if (hero < 0 || hero >= kHeroCount || size_t(hero) >= c.heroes->size()) return kNotReproduced;
        c.scenario->heroOwner[size_t(hero)] = uint8_t(p);
        if (!town) return kNotReproduced;  // town::placeInMap on NULL
        // Inlined here: town::placeInMap GOG 0x5c13b0 (hero, player, true): the town's entrance as the position.
        const uint32_t position =
            uint32_t(town->x) | uint32_t(town->y) << kPointYShift | (uint32_t(town->z) & kPointZMask) << kPointZShift;
        if (PlaceHero(hero, p, position, true, c) == kNotReproduced) return kNotReproduced;
        game::HeroLooks((*c.heroes)[size_t(hero)]);
        if (GiveTownSpells(*town, -1, c) == kNotReproduced) return kNotReproduced;
        if (Campaign8Map3(*c.world)) {
            const std::optional<int32_t> xp = Campaign8Experience(c);
            if (!xp || !game::GiveExperience((*c.heroes)[size_t(hero)], *xp, true, c.level)) return kNotReproduced;
        }
    }
    return 0;
}

}  // namespace h3::map

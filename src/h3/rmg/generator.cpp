// The generator's driver (generate 0x549930), the .h3m stream it writes (writeMap 0x54abf0, writeMapHeader
// 0x549cb0, the objects' writers 0x533170..0x5340c0, writeRmgObjectPrototype 0x54ae30, assignRmgTeams 0x54ab40) and
// generateToFile 0x54bf60. Reference: GOG HEROES3.EXE (homm3-decomp src/rmg.cpp).
#include <cstdio>
#include <cstring>

#include "h3/rmg/generator.h"
#include "h3/mod/options.h"
#include "h3/mod/sodsp_state.h"
#include "h3/rmg/rmg_ids.h"

#include "h3/res/gzip_writer.h"

namespace h3::rmg {

namespace {

constexpr int32_t kTerrainWater = kRmgTerrainWater;
constexpr int32_t kPlayerIndexMapSize = kRmgPlayerCount + 1;  // Generator::playerIndexMap: +1-based template players
// The two prototypes every generated map lists first.
constexpr int32_t kObjRandomMonster = content::Raw(content::ObjectType::RandomMonster);
constexpr int32_t kObjHole = content::Raw(content::ObjectType::Hole);
// A seer hut's quest and reward kinds as the .h3m stores them.
constexpr int32_t kQuestArtifacts = 5;
constexpr int32_t kRewardExperience = 1, kRewardResource = 5, kRewardCreatures = 10;
// The artifacts a map's banned list always holds (besides the combination artifacts): the SoD's unique pair.
constexpr size_t kArtVialOfDragonBlood = content::Raw(content::ArtifactId::VialOfDragonBlood);
constexpr size_t kArtArmageddonsBlade = content::Raw(content::ArtifactId::ArmageddonsBlade);
constexpr int32_t kWitchHutSkills =  // RMG_WITCH_HUT_ALLOWED_SKILLS
    0xffff & ~((1 << content::Raw(content::SecondarySkill::Navigation)) |
               (1 << content::Raw(content::SecondarySkill::Necromancy)));
constexpr size_t kAbArtifactCount = content::Raw(content::ArtifactId::AngelicAlliance);  // an AB map's 129 artifacts

const char* const kWaterNames[3] = {"None", "normal", "islands"};
const char* const kPlayerNames[kRmgPlayerCount] = {"red", "blue", "tan", "green", "orange", "purple", "teal", "pink"};
const char* const kTownNames[kRmgTownTypeCount] = {"castle",     "rampart", "tower",      "inferno", "necropolis",
                                   "dungeon",    "stronghold", "fortress", "conflux"};

// assignRmgTeams 0x54ab40.
void AssignTeams(int32_t teamCount, int32_t playerCount, int32_t firstTeam, const uint8_t* players, int8_t* teams,
                 Random& rng) {
    int32_t perTeam[kRmgPlayerCount] = {};
    int32_t team;
    if (teamCount > kRmgPlayerCount) throw NotReproduced{"team count"};
    for (team = 0; team < teamCount; ++team) perTeam[team] = playerCount / teamCount + (playerCount % teamCount > team);
    for (int32_t player = 0; player < kRmgPlayerCount; ++player) {
        if (!players[player]) continue;
        int32_t nonempty = 0;
        for (team = 0; team < teamCount; ++team)
            if (perTeam[team] > 0) ++nonempty;
        int32_t selected = rng.Next() % nonempty;
        for (team = 0; team < teamCount; ++team)
            if (perTeam[team] > 0 && --selected < 0) break;
        teams[player] = int8_t(firstTeam + team);
        if (team >= kRmgPlayerCount) throw NotReproduced{"team index"};
        --perTeam[team];
    }
}

}  // namespace

const char* TownChoiceName(int32_t player, int32_t choice) {
    // The original names the town by the player's index (the retail bug: red's choice is always "castle").
    // SoD_SP loaded (writeMapHeader +0x302 LoHook 0x54a4a2, handler 0x10004f20): by the choice's low byte as a signed
    // char, `eax = *(char*)&m_townChoices[p] << 2` before `mov edi, [eax + 0x68277c]`; outside the nine names it reads
    // other data (refused). HD+'s module wzx_HW does the same (0x54a49f, HW_SOD.dll 0x10023100).
    if (!mod::SodSpLoaded() && !mod::Current().hd.randomMapRules) return kTownNames[player];
    const int32_t name = int8_t(choice);
    if (name < 0 || name >= kRmgTownTypeCount) throw NotReproduced{"SoD_SP's town choice name past the table"};
    if (name != player) mod::NoteChange("SoD_SP: writeMapHeader's town choice name");
    return kTownNames[name];
}

int32_t ZoneLayout::PlayerIndexAt(int32_t index) const {
    constexpr int32_t kTailEnd = kPlayerIndexMapSize + 8;              // m_opaque0f04's eight dwords: 9..16
    constexpr int32_t kTownChoicesEnd = kTailEnd + kRmgPlayerCount;  // m_townChoices: 17..24
    if (index >= 0 && index < kPlayerIndexMapSize) return playerIndexMap[index];
    if (index >= kPlayerIndexMapSize && index < kTailEnd && playerIndexTailSet[index - kPlayerIndexMapSize])
        return playerIndexTail[index - kPlayerIndexMapSize];
    if (index >= kTailEnd && index < kTownChoicesEnd) return townChoices[index - kTailEnd];
    if (index == kTownChoicesEnd) return nextObjectId;  // +0xf44
    throw NotReproduced{"a template player past the player map (uninitialized generator memory)"};
}

int32_t ZoneLayout::TownChoiceAt(int32_t player) const {
    if (player >= 0 && player < kRmgPlayerCount) return townChoices[player];
    if (player == kRmgPlayerCount) return nextObjectId;  // +0xf44
    throw NotReproduced{"a town choice past m_townChoices"};
}

size_t Generator::MapPlayers(size_t selected) {
    // generate's frame (ebp-0x34..ebp-1): players[8] at 0x00, humanSlots[8] at 0x20, allSlots[8] at 0x28, the
    // selected template index at 0x30. A player or computer zone without a player index (-1) writes humanSlots[-1]
    // (the top byte of players[7], rewritten below) and allSlots[-1], which is humanSlots[7]; a slot search that runs
    // off the eight slots clears or reads allSlots[8], the low byte of the template index.
    uint8_t frame[0x34] = {};
    std::memcpy(frame + 0x30, &selected, 4);
    auto byteAt = [&](int32_t offset) -> uint8_t& {
        if (offset < 0 || offset >= 0x34) throw NotReproduced{"generate's frame"};
        return frame[offset];
    };
    for (const auto& slot : templates[selected]->zones) {
        if (slot->kind == kZoneHuman) {
            byteAt(0x20 + slot->playerIndex) = 1;
            byteAt(0x28 + slot->playerIndex) = 1;
        } else if (slot->kind == kZoneComputer) {
            byteAt(0x28 + slot->playerIndex) = 1;
        }
    }
    std::fill(std::begin(playerIndexMap), std::end(playerIndexMap), -1);  // (the memset's nine entries only)
    int32_t players[kRmgPlayerCount], count = 0;
    for (int32_t p = 0; p < kRmgPlayerCount; ++p)
        if (fixedHumanPlayers[p]) players[count++] = p;
    for (int32_t p = 0; p < kRmgPlayerCount; ++p)
        if (!fixedHumanPlayers[p]) players[count++] = p;
    std::memcpy(frame, players, sizeof players);
    // m_playerIndexMap[++slot] unchecked: a search that ran off the eight seats leaves slot at 8, and each player after
    // it takes the next index - 9..16 the m_opaque0f04 dwords (+0xf04), 17..24 m_townChoices, 25 m_nextObjectId.
    auto setMap = [&](int32_t index, int32_t player) {
        constexpr int32_t kTailEnd = kPlayerIndexMapSize + kRmgPlayerCount, kTownChoicesEnd = kTailEnd + kRmgPlayerCount;
        if (index < kPlayerIndexMapSize) {
            playerIndexMap[index] = player;
        } else if (index < kTailEnd) {
            playerIndexTail[index - kPlayerIndexMapSize] = player;
            playerIndexTailSet[index - kPlayerIndexMapSize] = true;
        } else if (index < kTownChoicesEnd) {
            townChoices[index - kTailEnd] = player;
        } else if (index == kTownChoicesEnd) {
            nextObjectId = player;
        } else {
            throw NotReproduced{"player map"};
        }
    };
    int32_t slot = 0, player;
    for (player = 0; player < humanPlayerCount; ++player) {
        while (slot < kRmgPlayerCount && !byteAt(0x20 + slot)) ++slot;
        byteAt(0x28 + slot) = 0;
        if (player >= kRmgPlayerCount) throw NotReproduced{"player map"};
        int32_t id;
        std::memcpy(&id, frame + 4 * player, 4);
        setMap(++slot, id);
    }
    slot = 0;
    for (; player < humanPlayerCount + computerPlayerCount; ++player) {
        while (slot < kRmgPlayerCount && !byteAt(0x28 + slot)) ++slot;
        if (player >= kRmgPlayerCount) throw NotReproduced{"player map"};
        int32_t id;
        std::memcpy(&id, frame + 4 * player, 4);
        setMap(++slot, id);
    }
    uint32_t index;
    std::memcpy(&index, frame + 0x30, 4);
    return index;
}

void Generator::CountPrimaryTowns() {
    std::fill(std::begin(primaryTownZoneCountsByAlignment), std::end(primaryTownZoneCountsByAlignment), 0);
    primaryTownZoneCount = 0;
    for (auto& z : zones) {
        if (!z->hasPrimaryTown) continue;
        // A zone without an alignment whose first town came from placeAdditionalTowns: index -1 of the counts is
        // m_primaryTownZoneCount (+0xf60) in the original.
        if (z->alignment == -1) ++primaryTownZoneCount;
        else if (uint32_t(z->alignment) < 9) ++primaryTownZoneCountsByAlignment[z->alignment];
        else throw NotReproduced{"alignment"};
        ++primaryTownZoneCount;
    }
}

bool Generator::Generate() {
    auto done = [&](Stage stage) {
        Note(stage, 0);
    };
    if (templates.empty()) return false;
    const size_t selected = size_t(rng.Next()) % templates.size();
    Template& t = *templates[selected];
    templateName = t.name;
    const size_t used = MapPlayers(selected);
    if (used >= templates.size()) throw NotReproduced{"template index"};
    Template& tz = *templates[used];
    InitializeZones(*this, tz, rng);
    done(Stage::InitializeZones);
    for (int32_t level = 0; level < levels; ++level) {
        BuildZoneBoundaries(*this, tz, level, rng);
        done(Stage::BuildZoneBoundaries);
    }
    PaintZoneTerrain(*this, rng);
    done(Stage::PaintZoneTerrain);
    for (size_t i = 0; i < zones.size(); ++i) {
        PlacePrimaryTown(*zones[i]);
        done(Stage::PlacePrimaryTown);
    }
    for (size_t i = 0; i < zones.size(); ++i) {
        PlaceAdditionalTowns(*zones[i]);
        done(Stage::PlaceAdditionalTowns);
    }
    PrepareZoneConnections();
    done(Stage::PrepareZoneConnections);
    for (size_t i = 0; i < zones.size(); ++i)
        if (zones[i]->templateZone->kind == kZoneJunction && zones[i]->terrain != kTerrainWater) {
            PrepareJunctionZone(*zones[i]);
            done(Stage::PrepareJunctionZone);
        }
    PlaceMines();
    done(Stage::PlaceMines);
    CountPrimaryTowns();
    BuildZoneConnectionPaths();
    done(Stage::BuildZoneConnectionPaths);
    for (size_t i = 0; i < zones.size(); ++i) {
        PlaceZoneTreasures(*zones[i]);
        Advance(6900 / int32_t(zones.size()));
        done(Stage::PlaceZoneTreasures);
    }
    if (levels > 1) {
        DecorateUnderground();
        done(Stage::DecorateUnderground);
    }
    MarkCoastalTiles();
    done(Stage::MarkCoastalTiles);
    DecorateMap();
    done(Stage::DecorateMap);
    CreateRoads();
    done(Stage::CreateRoads);
    CreateRivers();
    done(Stage::CreateRivers);
    return true;
}

void Generator::WriteMapHeader(std::vector<uint8_t>& out) {
    Writer w{out};
    static const int32_t kVersions[3] = {14, 21, 28};
    if (uint32_t(mapVersion) >= 3) throw NotReproduced{"map version"};
    w.U32(kVersions[mapVersion]);
    w.U8(1);
    w.U32(width);
    w.U8(levels > 1);
    w.String(hd.title.empty() ? "Random Map" : hd.title);
    // HD+'s LoHook 0x54a1a0 (HD_SOD 0x0109a190), at the function's entry: the description shows a number drawn from the
    // game's stream near the seed.
    const uint32_t realSeed = uint32_t(randomSeed);
    const bool hdPlusRules = mod::Current().hd.randomMapRules;
    if (hdPlusRules) {
        constexpr uint32_t kFarthestBelow = 0x8000, kNearestBelow = 0x1000;
        randomSeed = rng.Range(int32_t(realSeed - kFarthestBelow), int32_t(realSeed - kNearestBelow));
        mod::NoteChange("HD+: the seed in a random map's description");
    }
    char buffer[64];
    std::string description = "Map created by the Random Map Generator.  Template was " + templateName +
                              ", Random seed was ";
    std::snprintf(buffer, sizeof buffer, "%i", randomSeed);
    description += buffer;
    std::snprintf(buffer, sizeof buffer, ", size %i, levels %i, humans %i, computers %i, water ", width, levels,
                  humanPlayerCount, computerPlayerCount);
    description += buffer;
    if (uint32_t(waterContent) >= 3) throw NotReproduced{"water content"};
    description += kWaterNames[waterContent];
    std::snprintf(buffer, sizeof buffer, ", monsters %i", monsterStrength);
    description += buffer;
    if (mapVersion == kMapRoe) description += ", original map";
    else if (mapVersion == kMapAb) description += ", first expansion map";
    else description += ", second expansion map";
    for (int32_t p = 0; p < kRmgPlayerCount; ++p) {
        if (fixedHumanPlayers[p]) description += std::string(", ") + kPlayerNames[p] + " is human";
        if (townChoices[p] != -1)
            description += std::string(", ") + kPlayerNames[p] + " town choice is " + TownChoiceName(p, townChoices[p]);
    }
    // writeMapHeader's `char description[500]` sits at [ebp-0x324] (RMG-04a, GOG 0x549cb0): sprintf / strcat write
    // strlen + 1 bytes unchecked. Up to 691 characters the overrun stays in locals written before they are read again
    // (mainTowns [ebp-0x130] and legalAlignments [ebp-0xb0] cleared after the write, the hero flags' bytes [ebp-0xd0],
    // the bit vector [ebp-0x90], the zeroed [ebp-0x88..-0x78]) and mapName's allocator byte [ebp-0x74]; from 692 on it
    // reaches mapName's _Ptr [ebp-0x70], which the inlined destructor dereferences at the end (_Ptr[-1] read and
    // decremented: unknown memory) - and a longer one the strcat loop's own counters. Such a description (a template
    // name of roughly 160 to 520 characters or more, by the seats and town choices; rmg.txt does not limit it) is
    // refused.
    constexpr size_t kLongestHarmlessDescription = 691;
    if (hdPlusRules) {
        // LoHooks 0x54a50c, 0x54a52c (0x0109a1e0, 0x0109a270): behind the text, the seed itself as eight nibbles, the
        // lowest first, and a zero, all counted in the string's length.
        constexpr int kNibbles = 8, kNibbleBits = 4, kNibbleMask = 0xf;
        for (int nibble = 0; nibble < kNibbles; ++nibble) description += char(realSeed >> nibble * kNibbleBits & kNibbleMask);
        description += '\0';
    }
    if (description.size() > kLongestHarmlessDescription) throw NotReproduced{"map description past its stack buffer"};
    w.String(description);
    w.U8(1);
    if (mapVersion >= kMapAb) w.U8(0);
    uint8_t canBeHuman[kRmgPlayerCount] = {}, canBeComputer[kRmgPlayerCount] = {};
    int32_t legalAlignments[kRmgPlayerCount] = {};
    MapPosition mainTowns[kRmgPlayerCount] = {};
    int32_t generatedHumanTowns = 0;
    for (auto& zp : zones) {
        const Zone& zone = *zp;
        const TemplateZone& tz = *zone.templateZone;
        int32_t player = tz.playerIndex;
        if (player < 0) continue;
        // asm 0x54a0da..0x54a0e5: m_playerIndexMap[player + 1] unchecked (DI2-Q7-2: past it m_opaque0f04, then
        // m_townChoices; PlayerIndexAt).
        player = PlayerIndexAt(player + 1);
        if (player < 0 || !zone.hasPrimaryTown) continue;
        // A seat past 7 (a town choice 8 read as a seat) indexes the frame's 8-entry canBeHuman / canBeComputer /
        // mainTowns / legalAlignments past their ends: not emulated.
        if (player >= kRmgPlayerCount) throw NotReproduced{"a header seat past the frame's arrays"};
        if (tz.kind == kZoneHuman && !canBeHuman[player]) {
            ++generatedHumanTowns;
            canBeHuman[player] = 1;
            mainTowns[player] = zone.primaryTownEntrance;
        }
        if (tz.kind == kZoneComputer && !canBeComputer[player]) {
            canBeComputer[player] = 1;
            mainTowns[player] = zone.primaryTownEntrance;
        }
        legalAlignments[player] |= int32_t(1u << (uint32_t(zone.alignment) & 31));
    }
    generatedHumanTowns -= humanPlayerCount;
    int32_t reverse = kRmgPlayerCount - 1;
    do {
        if (canBeHuman[reverse] && !fixedHumanPlayers[reverse] && generatedHumanTowns > 0) {
            canBeComputer[reverse] = 1;
            canBeHuman[reverse] = 0;
            --generatedHumanTowns;
        }
    } while (reverse-- != 0);
    computerPlayerCount = humanPlayerCount = 0;
    for (int32_t p = 0; p < kRmgPlayerCount; ++p) {
        w.U8(canBeHuman[p]);
        w.U8(canBeHuman[p] || canBeComputer[p]);
        w.U8(0);
        if (mapVersion >= kMapSod) w.U8(0);
        if (mapVersion >= kMapAb) w.U16(legalAlignments[p]);
        else w.U8(legalAlignments[p]);
        w.U8(0);
        if (!canBeHuman[p] && !canBeComputer[p]) {
            w.U8(0);
        } else {
            if (canBeHuman[p]) ++humanPlayerCount;
            else ++computerPlayerCount;
            w.U8(1);
            if (mapVersion >= kMapAb) w.U8(1), w.U8(-1);
            w.U8(mainTowns[p].x), w.U8(mainTowns[p].y), w.U8(mainTowns[p].z);
        }
        w.U8(0);
        w.U8(-1);
        if (mapVersion >= kMapAb) w.U8(0), w.U32(0);
    }
    w.U8(-1);
    w.U8(-1);
    if (!computerTeamCount) computerTeamCount = computerPlayerCount;
    if (!humanTeamCount) humanTeamCount = humanPlayerCount;
    if (!computerPlayerCount) humanTeamCount = std::max(humanTeamCount, 2);
    if (hd.teams) {
        w.U8(kRmgPlayerCount);
        w.Bytes(hd.teams->data(), hd.teams->size());
        mod::NoteChange("HD.UI.Ext.ScenarioMgr: a random map's teams");
    } else if (humanTeamCount >= humanPlayerCount && computerTeamCount >= computerPlayerCount) {
        w.U8(0);
    } else {
        int8_t teams[kRmgPlayerCount] = {};
        humanTeamCount = std::max(humanTeamCount, 1);
        computerTeamCount = std::max(computerTeamCount, 1);
        humanTeamCount = std::min(humanTeamCount, humanPlayerCount);
        computerTeamCount = std::min(computerTeamCount, computerPlayerCount);
        AssignTeams(humanTeamCount, humanPlayerCount, 0, canBeHuman, teams, rng);
        AssignTeams(computerTeamCount, computerPlayerCount, humanTeamCount, canBeComputer, teams, rng);
        w.U8(humanTeamCount + computerTeamCount);
        w.Bytes(teams, kRmgPlayerCount);
    }
    {
        std::vector<bool> heroes(mapVersion >= kMapAb ? kRmgHeroCount : kRmgRoeHeroCount);
        for (size_t h = 0; h < heroes.size(); ++h) heroes[h] = !disabledHeroes[h];
        w.Bits(heroes);
    }
    if (mapVersion >= kMapAb) w.U32(0);
    if (mapVersion >= kMapSod) w.U8(0);
    w.Zeros(31);
    std::vector<bool> disabledArtifacts(kRmgArtifactCount);
    for (size_t a = 0; a < kRmgArtifactCount; ++a) disabledArtifacts[a] = (*data.artifacts)[a].comboIndex != -1;
    disabledArtifacts[kArtArmageddonsBlade] = true;
    disabledArtifacts[kArtVialOfDragonBlood] = true;
    if (mapVersion >= kMapSod) {
        w.Bits(disabledArtifacts);
    } else if (mapVersion >= kMapAb) {
        disabledArtifacts.resize(kAbArtifactCount);
        w.Bits(disabledArtifacts);
    }
    if (mapVersion >= kMapSod) {
        w.Bits(std::vector<bool>(kRmgHeroSpellCount));
        w.Bits(std::vector<bool>(kRmgSecondarySkillCount));
        w.Zeros(kRmgHeroCount);
    }
}

void Generator::WritePrototype(std::vector<uint8_t>& out, const map::ObjectTypeRecord& t) {
    Writer w{out};
    w.String(map::ObjectImageName(*data.images, t.image));
    for (int mask = 0; mask < 2; ++mask) {
        uint8_t bytes[kRmgFootprintHeight] = {};  // a bit per cell, 8 cells a row
        int32_t bit = 0;
        for (uint32_t y = kRmgFootprintHeight; y--;)
            for (int32_t x = kRmgFootprintWidth - 1; x >= 0; --x) {
                if (mask ? IsTriggerCell(t, uint32_t(x), y) : IsPassableCell(t, uint32_t(x), y))
                    bytes[bit / 8] |= uint8_t(1 << (bit % 8));
                ++bit;
            }
        w.Bytes(bytes, kRmgFootprintHeight);
    }
    w.U16(int32_t(t.terrains & kRmgTerrainMask));
    w.U16(int32_t(t.editorTerrains & kRmgTerrainMask));
    w.U32(t.type);
    w.U32(t.subtype);
    w.U8(t.group);
    w.U8(t.flat);
    w.Zeros(16);
}

// type_object::write GOG 0x533170: the position (three bytes), the prototype's index and five reserved bytes.
void Generator::WriteObjectBase(Writer& w, const Object& o) {
    w.U8(o.position.x), w.U8(o.position.y), w.U8(o.position.z);
    w.U32(o.properties->prototypeIndex);
    w.Zeros(5);
}

// type_monster::write GOG 0x5331f0: the object id (AB), the count, the disposition, no message, resources,
// artifact, flags or never-flee, two reserved bytes.
void Generator::WriteMonster(Writer& w, const Object& o) {
    WriteObjectBase(w, o);
    if (mapVersion >= kMapAb) w.U32(o.objectId);
    w.U16(o.count);
    w.U8(o.disposition);
    w.U8(0), w.U8(0), w.U8(0);
    w.U16(0);
}

// type_town::write GOG 0x5332f0: the object id (AB), the owner, no name, garrison or custom buildings, the fort, the
// spells (AB: obligatory too), no events, the alignment (SoD: -1), three reserved bytes.
void Generator::WriteTown(Writer& w, const Object& o) {
    WriteObjectBase(w, o);
    if (mapVersion >= kMapAb) w.U32(o.objectId);
    w.U8(o.player);
    w.U8(0), w.U8(0), w.U8(0), w.U8(0);
    w.U8(o.hasFort);
    if (mapVersion >= kMapAb) w.Zeros(9);
    w.Zeros(9);
    w.U32(0);
    if (mapVersion >= kMapSod) w.U8(-1);
    w.Zeros(3);
}

// type_flaggable::write GOG 0x533460: no owner (-1), three reserved bytes.
void Generator::WriteFlaggable(Writer& w, const Object& o) {
    WriteObjectBase(w, o);
    w.U8(-1);
    w.Zeros(3);
}

// type_random_artifact::write GOG 0x533500 (the quest artifact keeps it): no message.
void Generator::WriteRandomArtifact(Writer& w, const Object& o) {
    WriteObjectBase(w, o);
    w.U8(0);
}

// type_resource_lump::write GOG 0x5335c0: no message, a random amount, four reserved bytes.
void Generator::WriteResourceLump(Writer& w, const Object& o) {
    WriteObjectBase(w, o);
    w.U8(0);
    w.U32(0);
    w.U32(0);
}

// type_black_box::write GOG 0x5336f0: no message, the experience, no mana, morale or luck, the resources, no primary
// skills, secondary skills or artifacts, the spells, the creatures (one stack or none), eight reserved bytes.
void Generator::WriteBlackBox(Writer& w, const Object& o) {
    WriteObjectBase(w, o);
    w.U8(0);
    w.U32(o.experience);
    w.U32(0);
    w.U8(0), w.U8(0);
    for (int32_t r : o.resources) w.U32(r);
    w.U32(0);
    w.U8(0), w.U8(0);
    w.U8(int32_t(o.spells.size()));
    for (int32_t s : o.spells) w.U8(s);
    if (o.creatureType == -1) {
        w.U8(0);
    } else {
        w.U8(1);
        if (mapVersion >= kMapAb) w.U16(o.creatureType);
        else w.U8(o.creatureType);
        w.U16(o.creatureCount);
    }
    w.U32(0);
    w.U32(0);
}

// type_seer_hut::write GOG 0x533a90: the artifact quest (AB: its kind, one artifact, no deadline, three empty texts),
// then one reward: experience, else creatures, else the resource; two reserved bytes.
void Generator::WriteSeerHut(Writer& w, const Object& o) {
    WriteObjectBase(w, o);
    if (mapVersion >= kMapAb) {
        w.U8(kQuestArtifacts), w.U8(1), w.U16(o.artifact), w.U32(-1), w.U32(0), w.U32(0), w.U32(0);
    } else {
        w.U8(o.artifact);
    }
    if (o.experience > 0) {
        w.U8(kRewardExperience), w.U32(o.experience);
    } else if (o.creatureType != -1) {
        w.U8(kRewardCreatures);
        if (mapVersion >= kMapAb) w.U16(o.creatureType);
        else w.U8(o.creatureType);
        w.U16(o.creatureCount);
    } else {
        w.U8(kRewardResource), w.U8(o.resourceType), w.U32(o.resourceCount);
    }
    w.U16(0);
}

// type_hero::write GOG 0x533c80: the prison's hero: the object id (AB), no owner, the hero, no name, the experience
// (SoD: a flag first), no portrait, skills, army, artifacts, biography; the sex (-1), the spells and primary skills
// (AB), 16 reserved bytes.
void Generator::WriteHero(Writer& w, const Object& o) {
    WriteObjectBase(w, o);
    if (mapVersion >= kMapAb) w.U32(o.objectId);
    w.U8(-1);
    w.U8(o.heroIndex);
    w.U8(0);
    if (mapVersion >= kMapSod) {
        w.U8(o.experience != 0);
        if (o.experience != 0) w.U32(o.experience);
    } else {
        w.U32(o.experience);
    }
    w.U8(0), w.U8(0), w.U8(0), w.U8(0), w.U8(0);
    w.U8(-1);
    if (mapVersion >= kMapAb) {
        w.U8(0), w.U8(-1);
        if (mapVersion >= kMapSod) w.U8(0), w.U8(0);
        else w.U8(-2);
    }
    w.Zeros(16);
}

// type_scholar::write GOG 0x533e70: a random reward (-1), its value 0, six reserved bytes.
void Generator::WriteScholar(Writer& w, const Object& o) {
    WriteObjectBase(w, o);
    w.U8(-1), w.U8(0), w.U32(0), w.U16(0);
}

// type_shrine::write GOG 0x533f40: a random spell (-1), three reserved bytes.
void Generator::WriteShrine(Writer& w, const Object& o) {
    WriteObjectBase(w, o);
    w.U8(-1), w.U16(0), w.U8(0);
}

// type_spell_scroll::write GOG 0x533ff0: no message, the spell, three reserved bytes.
void Generator::WriteSpellScroll(Writer& w, const Object& o) {
    WriteObjectBase(w, o);
    w.U8(0), w.U8(o.spell), w.U16(0), w.U8(0);
}

uint32_t WitchHutSkills() { return mod::HdMapRules() ? mod::kHdWitchHutSkills : uint32_t(kWitchHutSkills); }

// The witch hut's write: the allowed skills (AB: the first 16 skills but Navigation and Necromancy, 0xefdf).
void Generator::WriteWitchHut(Writer& w, const Object& o) {
    WriteObjectBase(w, o);
    if (mapVersion >= kMapAb) w.U32(WitchHutSkills());
}

// The object's write (a virtual call).
void Generator::WriteObject(std::vector<uint8_t>& out, const Object& o) {
    Writer w{out};
    switch (o.kind) {
    case ObjectKind::Monster: WriteMonster(w, o); break;
    case ObjectKind::Town: WriteTown(w, o); break;
    case ObjectKind::Flaggable: WriteFlaggable(w, o); break;
    case ObjectKind::Artifact:
    case ObjectKind::QuestArtifact: WriteRandomArtifact(w, o); break;
    case ObjectKind::ResourceLump: WriteResourceLump(w, o); break;
    case ObjectKind::BlackBox: WriteBlackBox(w, o); break;
    case ObjectKind::SeerHut: WriteSeerHut(w, o); break;
    case ObjectKind::Hero: WriteHero(w, o); break;
    case ObjectKind::Scholar: WriteScholar(w, o); break;
    case ObjectKind::Shrine: WriteShrine(w, o); break;
    case ObjectKind::SpellScroll: WriteSpellScroll(w, o); break;
    case ObjectKind::WitchHut: WriteWitchHut(w, o); break;
    default: WriteObjectBase(w, o); break;
    }
}

// TRmgMapItem::write GOG 0x532890: the terrain, river and road with their frames, then the flips and the coastal
// flag as one byte.
void Generator::WriteCell(Writer& w, const MapCell& c) {
    w.U8(c.terrain), w.U8(c.frame), w.U8(c.riverType), w.U8(c.riverFrame), w.U8(c.roadType), w.U8(c.roadFrame);
    int32_t flags = 0;
    if (c.flipX) flags |= kRmgTileTerrainFlipX;
    if (c.flipY) flags |= kRmgTileTerrainFlipY;
    if (c.riverFlipX) flags |= kRmgTileRiverFlipX;
    if (c.riverFlipY) flags |= kRmgTileRiverFlipY;
    if (c.roadFlipX) flags |= kRmgTileRoadFlipX;
    if (c.roadFlipY) flags |= kRmgTileRoadFlipY;
    if (c.coastal) flags |= kRmgTileCoastal;
    w.U8(flags);
}

bool Generator::WriteMap(std::vector<uint8_t>& out) {
    WriteMapHeader(out);
    Writer w{out};
    w.U32(0);
    for (const MapCell& c : cells) WriteCell(w, c);
    int32_t prototypeCount = 2;
    for (auto& list : prototypes)
        for (Prototype* p : list)
            if (int32_t(p->refCount) > 0) p->prototypeIndex = prototypeCount++;
    w.U32(prototypeCount);
    if (prototypes[kObjRandomMonster].empty() || prototypes[kObjHole].empty()) throw NotReproduced{"reserved prototypes"};
    WritePrototype(out, *prototypes[kObjRandomMonster][0]->type);
    WritePrototype(out, *prototypes[kObjHole][0]->type);
    for (auto& list : prototypes)
        for (Prototype* p : list)
            if (int32_t(p->refCount) > 0) WritePrototype(out, *p->type);
    w.U32(int32_t(objects.size()));
    for (const Object* o : objects)
        if (Traits(Type(o).type).decor) WriteObject(out, *o);
    for (const Object* o : objects)
        if (!Traits(Type(o).type).decor) WriteObject(out, *o);
    Advance(2000);
    w.U32(0);
    return true;
}

GenerateResult GenerateToFile(GeneratorRequest& request, const GeneratorData& data, int32_t seed, Random& rng,
                              std::vector<uint8_t>& out, const Checkpoint* checkpoint, ProgressBar* progress) {
    int32_t strength = request.monsterStrength + 3;
    if (strength < 1) strength = 1;
    if (strength > 5) strength = 5;
    if (request.humanPlayers + request.computerPlayers < 2) request.humanPlayers = 1, request.computerPlayers = 1;
    Generator generator(data, request, strength, seed, rng, progress);
    if (mod::Current().hd.fixRmgStartingHeroInPrison)
        PrisonExclusionFrom(mod::RmgLobbyHeroes(), generator.prisonExcluded);  // HD's LoHook 0x54c4db
    generator.checkpoint = checkpoint;
    generator.hd = request.hd;
    for (int32_t seat = 0; seat < kRmgPlayerCount; ++seat) {
        if (request.humanSeats[seat]) generator.fixedHumanPlayers[seat] = 1;
        generator.townChoices[seat] = request.townChoices[seat];
    }
    if (!generator.Generate()) return GenerateResult::GenerationFailed;
    out.clear();
    if (!generator.WriteMap(out)) return GenerateResult::WriteFailed;
    return GenerateResult::Ok;
}

GenerateResult GenerateRandomMap(GeneratorRequest& request, const GeneratorData& data, int32_t seed, Random& rng,
                                 const std::string& path, std::vector<uint8_t>* memory, ProgressBar* progress) {
    res::GzWriter file;
    // Inlined here: TGzFile::TGzFile GOG 0x4d6c50 (the gz file's member initializers; Open opens it)
    if (!(memory ? file.OpenMemory("wb6") : file.Open(path, "wb6"))) return GenerateResult::OpenFailed;
    std::vector<uint8_t> stream;
    GenerateResult result = GenerateToFile(request, data, seed, rng, stream, nullptr, progress);
    // writeMap's last write decides the result: every write is a gzwrite of the whole stream so far.
    if (!stream.empty() && file.Write(stream.data(), unsigned(stream.size())) != int(stream.size()) &&
        result == GenerateResult::Ok)
        result = GenerateResult::WriteFailed;
    file.Close();
    if (memory) *memory = file.Data();
    return result;
}

}  // namespace h3::rmg

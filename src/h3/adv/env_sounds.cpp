#include "h3/adv/env_sounds.h"

#include <cstring>
#include <vector>

#include "h3/adv/terrain_cost.h"
#include "h3/game/adventure_data.h"
#include "h3/map/h3m_objects.h"

namespace h3::adv {

const std::array<const char*, kEnvSoundCount> kLoopingSoundNames = {
    "LoopAnim.wav", "LoopArch.wav", "LoopAren.wav", "LoopBehe.wav", "LoopBird.wav", "LoopBuoy.wav", "LoopCamp.wav",
    "LoopCave.wav", "LoopDead.wav", "LoopDevl.wav", "LoopDog.wav", "LoopDrag.wav", "LoopFact.wav", "LoopFall.wav",
    "LoopFire.wav", "LoopFlag.wav", "LoopFoun.wav", "LoopGemP.wav", "LoopGrem.wav", "LoopGrif.wav", "LoopHarp.wav",
    "LoopHors.wav", "LoopHydr.wav", "LoopLear.wav", "LoopLumb.wav", "LoopMagi.wav", "LoopMark.wav", "LoopMerc.wav",
    "LoopMill.wav", "LoopMine.wav", "LoopMon1.wav", "LoopMon2.wav", "LoopMonk.wav", "LoopMons.wav", "LoopOrc.wav",
    "LoopPega.wav", "LoopPike.wav", "LoopSanc.wav", "LoopShrin.wav", "LoopStar.wav", "LoopSulf.wav", "LoopSwar.wav",
    "LoopSwor.wav", "LoopTita.wav", "LoopUnic.wav", "LoopVolc.wav", "Loopair.wav", "loopcrys.wav", "loopcurs.wav",
    "loopden.wav", "loopdwar.wav", "loopeart.wav", "loopelf.wav", "loopfaer.wav", "loopgard.wav", "loopgate.wav",
    "loopgobl.wav", "looplepr.wav", "loopmant.wav", "loopmedu.wav", "loopnaga.wav", "loopogre.wav", "loopsire.wav",
    "loopskel.wav", "looptav.wav", "loopvent.wav", "loopwind.wav", "loopwhir.wav", "loopwolf.wav", "loopocea.wav"
};

const std::array<int32_t, 8> kEnvSoundVolumes = {32, 28, 20, 10, 3, 2, 1, 0};

namespace {

constexpr int32_t kWaterTerrain = 8;           // eTerrainWater
constexpr int32_t kShoreFrames = 21;           // water ground frames below this one border the land
constexpr int32_t kShoreSound = 69;
constexpr int32_t kAbandonedMineSound = 7;
constexpr int32_t kGarrisonSound = 41, kAntiMagicGarrisonSound = 25;
constexpr int32_t kElementalConfluxSound = 43, kGolemFactorySound = 12;
constexpr int32_t kCursedGroundSound = 48, kMagicPlainsSound = 25, kVolcanoSound = 45;
constexpr int32_t kSwordsmanGeneratorSound = 42;  // the first dwellings' default arm
constexpr int32_t kExtraLargeMapWidth = 144;
constexpr int32_t kChannel = 3;                // memCindex

// The adventure object types getSoundId switches on (TAdventureObjectType).
constexpr int32_t kNothing = 0, kCreatureBank = 16, kCreatureGenerator1 = 17, kCreatureGenerator4 = 20,
                  kCursedGround = 21, kGarrison = 33, kMagicPlains = 46, kMine = 53, kTerrainVolcano = 158;

// The trigger objects with one sound (type, sound id): the switch's plain arms.
struct TypeSound {
    int16_t type;
    int8_t sound;
};
constexpr TypeSound kTriggerSounds[] = {
    {4, 2}, {7, 26}, {11, 5}, {12, 6}, {23, 41}, {25, 11}, {28, 53}, {30, 16}, {31, 13}, {32, 54}, {35, 41},
    {43, 30}, {44, 30}, {45, 31}, {47, 25}, {48, 16}, {51, 27}, {55, 57}, {60, 14}, {61, 39}, {64, 15}, {78, 27},
    {80, 37}, {84, 8}, {87, 24}, {88, 38}, {89, 38}, {90, 38}, {92, 62}, {94, 21}, {95, 64}, {96, 37}, {97, 49},
    {99, 26}, {100, 23}, {103, 55}, {106, 12}, {107, 41}, {109, 28}, {111, 67}, {112, 66},
};

// The creature banks' sounds by subtype 0..6 (cyclops, dwarf, griffin, imp, medusa, naga, dragon fly hive).
constexpr int8_t kBankSounds[7] = {7, 50, 19, 14, 59, 60, 23};
// The mines' sounds by resource 0..6 (wood, mercury, ore, sulfur, crystal, gems, gold).
constexpr int8_t kMineSounds[7] = {24, 39, 40, 40, 47, 17, 29};
// The first dwellings' sounds by creature (g_creatureGenerator1Types 0x63d570 of the subtype); creatures 0..115 not
// listed and every other value get the swordsman's.
constexpr TypeSound kGenerator1Sounds[] = {
    {0, 36}, {2, 1}, {4, 19}, {6, 42}, {8, 32}, {10, 21}, {12, 37}, {14, 21}, {16, 50}, {18, 52}, {20, 35}, {22, 54},
    {24, 44}, {26, 11}, {28, 18}, {30, 19}, {34, 25}, {36, 25}, {38, 60}, {40, 43}, {42, 14}, {44, 65}, {46, 10},
    {48, 7}, {50, 14}, {52, 65}, {54, 9}, {56, 63}, {58, 8}, {60, 8}, {62, 8}, {64, 8}, {66, 8}, {68, 11}, {70, 7},
    {72, 20}, {74, 7}, {76, 59}, {78, 0}, {80, 58}, {82, 11}, {84, 56}, {86, 68}, {88, 34}, {90, 61}, {92, 4},
    {94, 7}, {96, 3}, {98, 34}, {100, 1}, {102, 0}, {104, 23}, {106, 33}, {108, 33}, {110, 22}, {112, 46}, {113, 51},
    {114, 14}, {115, 16},
};

// g_creatureGenerator1Types 0x63d570: the creature of each first-dwelling subtype (game::kDwellingCreatures). nullopt:
// a subtype past the table (the original reads the exe's data around it).
std::optional<int32_t> Generator1Creature(int32_t subtype) {
    if (subtype < 0 || subtype >= game::kDwellingSubtypeCount) return std::nullopt;
    return game::kDwellingCreatures[subtype];
}

int32_t Lookup(const TypeSound* table, size_t count, int32_t key, int32_t fallback) {
    for (size_t i = 0; i < count; ++i)
        if (table[i].type == key) return table[i].sound;
    return fallback;
}

uint32_t SoundBit(int32_t id) { return 1u << (uint32_t(id) & 31); }  // x86 shl: the count mod 32

// checkLoadSample (inlined in GOG): an id past the samples does nothing; a sample not cached is loaded after
// trimLoopingSounds(4).
void CheckLoadSample(const EnvSoundWorld& w, EnvSounds& s, int32_t id) {
    if (id <= kNoEnvSound || id >= kEnvSoundCount) return;
    if (s.loaded[size_t(id)]) return;
    TrimLoopingSounds(w, s, 4);
    s.loaded[size_t(id)] = w.host->LoadSample(id);
    s.volume[size_t(id)] = s.looping[size_t(id)] = s.channel[size_t(id)] = 0;
}

}  // namespace

std::optional<int32_t> GetSoundId(const map::NewMapGame& g, int32_t x, int32_t y, int32_t z) {
    const map::MapBody& b = g.map.map.body;
    const int64_t at = (int64_t(z) * b.size + y) * b.size + x;  // NewfullMap::cell: the map's own size
    if (at < 0 || at >= int64_t(b.cells.size())) return std::nullopt;
    const map::MapCell& c = b.cells[size_t(at)];
    // The ground frame is read as a signed byte: frames 128..255 count as shore too.
    if (c.terrain == kWaterTerrain && int8_t(c.terrainSprite) < kShoreFrames) return kShoreSound;
    if (c.flags & 0x1000) {  // m_isTrigger
        switch (c.objectType) {
        case kCreatureBank: {
            const int32_t kind = c.objectSubtype;
            return kind >= 0 && kind < 7 ? int32_t(kBankSounds[kind]) : kNoEnvSound;
        }
        case kMine: {
            // The mine record of the cell's data (the whole word: getMine(m_extraInfo)).
            const std::vector<map::Mine>& mines = g.map.map.objects.mines;
            if (c.setup >= mines.size()) return std::nullopt;
            const map::Mine& mine = mines[c.setup];
            if (mine.abandoned) return kAbandonedMineSound;
            const int32_t type = int8_t(mine.type);
            return type >= 0 && type < 7 ? int32_t(kMineSounds[type]) : kNoEnvSound;
        }
        case kGarrison:
            if (c.objectSubtype == 0) return kGarrisonSound;
            if (c.objectSubtype == 1) return kAntiMagicGarrisonSound;
            return kNoEnvSound;
        case kCreatureGenerator1: {
            const std::optional<int32_t> creature = Generator1Creature(c.objectSubtype);
            if (!creature) return std::nullopt;
            return Lookup(kGenerator1Sounds, std::size(kGenerator1Sounds), *creature, kSwordsmanGeneratorSound);
        }
        case kCreatureGenerator4:
            if (c.objectSubtype == 0) return kElementalConfluxSound;
            if (c.objectSubtype == 1) return kGolemFactorySound;
            return kNoEnvSound;
        default:
            return Lookup(kTriggerSounds, std::size(kTriggerSounds), c.objectType, kNoEnvSound);
        }
    }
    if (c.objectType == kNothing) {
        // NewmapCell::getSpecialTerrain: a cell of type 0 never reads the heroes.
        static const std::vector<HeroUnder> kNoHeroes;
        const std::optional<int32_t> special = SpecialTerrain(c, g.map.map.objects, kNoHeroes);
        if (!special) return std::nullopt;
        if (*special == kCursedGround) return kCursedGroundSound;
        if (*special == kMagicPlains) return kMagicPlainsSound;
    } else if (c.objectType == kTerrainVolcano) {
        return kVolcanoSound;
    }
    return kNoEnvSound;
}

int InsertSound(const EnvSoundWorld& w, EnvSounds& s, int32_t x, int32_t y, int32_t z, int32_t soundPriority,
                int32_t soundsType) {
    // sound only (the host's EnvSoundHost): soundManager::stopSample GOG 0x599e80, soundManager::memorySample GOG
    // 0x59a210, ResourceManager::GetSample GOG 0x55c720 (checkLoadSample).
    if (x < 0 || y < 0 || z < 0 || x >= w.mapWidth || y >= w.mapHeight) return 0;
    const std::optional<int32_t> found = GetSoundId(*w.game, x, y, z);
    if (!found) return map::kNotReproduced;
    const int32_t id = *found;
    if (id == kNoEnvSound) return 0;
    for (EnvSounds::Slot& slot : s.slots) {
        if (slot.soundId == id) {
            if (slot.priority > soundPriority) {
                slot.priority = soundPriority;
                s.touched |= int32_t(SoundBit(slot.soundId));
            }
            return 0;
        }
    }
    if (soundsType == 1) return 0;
    int best = -1;
    int32_t bestPriority = soundPriority;
    for (int i = 0; i < kEnvSoundSlots; ++i) {
        if (s.slots[size_t(i)].priority > bestPriority) {
            bestPriority = s.slots[size_t(i)].priority;
            best = i;
        }
    }
    if (best == -1) return 0;
    EnvSounds::Slot& slot = s.slots[size_t(best)];
    if (slot.soundId != kNoEnvSound) {
        if (slot.soundId < 0 || slot.soundId >= kEnvSoundCount || !s.loaded[size_t(slot.soundId)])
            return map::kNotReproduced;  // m_loopedSample[id]->memSample: past the array or through NULL
        w.host->StopSample(slot.soundId);
    }
    slot.soundId = id;
    slot.priority = soundPriority;
    CheckLoadSample(w, s, id);
    // The sample's fields (NULL when GetSample failed: the original writes through it).
    if (!s.loaded[size_t(id)]) return map::kNotReproduced;
    if (soundPriority < 0 || soundPriority >= int32_t(kEnvSoundVolumes.size())) return map::kNotReproduced;
    s.volume[size_t(id)] = kEnvSoundVolumes[size_t(soundPriority)];
    s.looping[size_t(id)] = 0;
    s.channel[size_t(id)] = kChannel;
    w.host->MemorySample(id);
    s.touched ^= int32_t(SoundBit(slot.soundId));
    return 0;
}

int SetEnvironmentOrigin(const EnvSoundWorld& w, EnvSounds& s, int32_t x, int32_t y, int32_t z, int32_t reset) {
    // sound only (the host's EnvSoundHost): soundManager::stopSample GOG 0x599e80, soundManager::modifySample GOG
    // 0x599f40.
    constexpr int kRings = 4;
    if (!w.playSounds) return 0;
    for (EnvSounds::Slot& slot : s.slots) {
        if (slot.soundId == kNoEnvSound) continue;
        if (reset) {
            if (slot.soundId < 0 || slot.soundId >= kEnvSoundCount || !s.loaded[size_t(slot.soundId)])
                return map::kNotReproduced;
            w.host->StopSample(slot.soundId);
            slot.soundId = kNoEnvSound;
        }
        slot.priority = kEnvSlotIdle;
    }
    if (x == -1) return 0;  // the point's 10-bit x field
    if (!w.soundVolume) return 0;
    s.touched = 0;
    for (int32_t soundsType = 1; soundsType <= 2; ++soundsType) {
        if (InsertSound(w, s, x, y, z, 0, soundsType) != 0) return map::kNotReproduced;
        for (int32_t priority = 0; priority < kRings; ++priority) {
            for (int32_t i = 0; i < 2 * priority; ++i) {
                if (InsertSound(w, s, x - priority + i, y - priority, z, priority, soundsType) != 0 ||
                    InsertSound(w, s, x + priority, y - priority + i, z, priority, soundsType) != 0 ||
                    InsertSound(w, s, x + priority - i, y + priority, z, priority, soundsType) != 0 ||
                    InsertSound(w, s, x - priority, y + priority - i, z, priority, soundsType) != 0)
                    return map::kNotReproduced;
            }
        }
    }
    for (EnvSounds::Slot& slot : s.slots) {
        if (slot.soundId != kNoEnvSound && slot.priority > 5) {
            if (slot.soundId < 0 || slot.soundId >= kEnvSoundCount || !s.loaded[size_t(slot.soundId)])
                return map::kNotReproduced;
            w.host->StopSample(slot.soundId);
            slot.soundId = kNoEnvSound;
        }
        if (slot.soundId != kNoEnvSound && (uint32_t(s.touched) & SoundBit(slot.soundId))) {
            if (slot.priority < 0 || slot.priority >= int32_t(kEnvSoundVolumes.size())) return map::kNotReproduced;
            w.host->ModifySample(slot.soundId, 100, kEnvSoundVolumes[size_t(slot.priority)]);
        }
    }
    return 0;
}

void TrimLoopingSounds(const EnvSoundWorld& w, EnvSounds& s, int32_t maxSoundsAllowed) {
    if (w.highMemBuffer > 0) maxSoundsAllowed += w.highMemBuffer / 100;
    if (w.mapWidth != kExtraLargeMapWidth) ++maxSoundsAllowed;
    if (maxSoundsAllowed >= kEnvSoundCount) return;
    int32_t soundsFound = 0;
    std::array<uint8_t, kEnvSoundCount> save{};
    for (const EnvSounds::Slot& slot : s.slots)
        if (slot.soundId >= 0 && slot.soundId < kEnvSoundCount) ++save[size_t(slot.soundId)];
    for (uint8_t k : save)
        if (k) ++soundsFound;
    if (soundsFound < maxSoundsAllowed) {
        for (int i = 0; i < kEnvSoundCount; ++i) {
            if (!save[size_t(i)] && s.loaded[size_t(i)]) {
                ++soundsFound;
                ++save[size_t(i)];
                if (soundsFound >= maxSoundsAllowed) break;
            }
        }
    }
    for (int i = 0; i < kEnvSoundCount; ++i) {
        if (s.loaded[size_t(i)] && !save[size_t(i)]) {
            w.host->DisposeSample(i);
            s.loaded[size_t(i)] = false;
        }
    }
}

// advManager::eventSound GOG 0x4ab410: the switch over the object types (adventureobjecttype.h's numbers).
std::optional<const char*> EventSoundName(const map::NewMapGame& g, int32_t eventId, uint32_t extraInfo) {
    switch (eventId) {
    // not ported: launchSample GOG 0x59a590 — the caller's host plays the name (HumanTurn::eventSample).
    case 53: {  // MINE: game::getMine(extraInfo)->m_guards.hasCreatures (inlined here: armyGroup::hasCreatures GOG 0x4496a0)
        const std::vector<map::Mine>& mines = g.map.map.objects.mines;
        if (extraInfo >= mines.size()) return std::nullopt;
        for (int32_t t : mines[extraInfo].guards.types)
            if (t != -1) return "mystery.wav";
        return "flagmine.wav";
    }
    case 29: case 39: case 105: case 109: case 112:  // flotsam, lean-to, wagon, water wheel, windmill
        return "Genie.wav";
    case 84: case 108:  // sepulcher (crypt), warrior's tomb
        return "Graveyard.wav";
    case 2: case 6: case 7: case 22: case 57: case 63: case 97:  // altar, black box, black market, dead guy, obelisk,
        return "Mystery.wav";                                     // pyramid, thieves' den
    case 16: case 24: case 62: case 85:  // creature bank, derelict ship, prison, shipwreck
        return "Rogue.wav";
    case 9: case 10: case 103: case 212: case 215:  // border guard, border tent, subterranean gate, border gate, quest
        return "Cavehead.wav";                       // guard
    case 13: case 15: case 27: case 37: case 42: case 58: case 60:  // cartographer, cover of darkness, eye / hut of the
        return "Lighthouse.wav";                                    // magi, lighthouse, observatory, pillar of fire
    case 82: case 101:  // sea chest, treasure chest
        return "Chest.wav";
    case 12: case 38: case 55:  // campfire, idol of fortune, mystical garden
        return "Expernce.wav";
    case 17: case 20: case 33: case 35: case 78: case 107:  // dwellings 1 and 4, garrison, hill fort, refugee camp,
        return "Military.wav";                              // school of war
    case 4: case 23: case 51:  // arena, defense tower (Marletto), mercenary camp
        return "Nomad.wav";
    case 5: case 86:  // artifact, shipwreck survivor
        return "Treasure.wav";
    case 47: case 48: case 49:  // school of magic, magic spring, magic well
        return "Faerie.wav";
    case 41: case 61: case 81: case 100: case 102: case 104: case 113:  // library, star axis, scholar, learning stone,
        return "Gazebo.wav";                                            // tree of knowledge, university, witch hut
    case 11: case 31: case 56: case 64: case 110:  // buoy, fountain of youth, oasis, rally flag, watering hole
        return "Morale.wav";
    case 14: case 28: case 30: case 52:  // clover field (swan pond), faerie ring, fountain of fortune, mermaid
        return "Luck.wav";
    case 32: case 80:  // garden of revelation, sanctuary
        return "GetProtection.wav";
    case 88: case 89: case 90: case 96:  // the three shrines, temple
        return "Temple.wav";
    case 59: case 87: case 91: case 94: case 95: case 99: case 106:  // ocean bottle, shipyard, sign, stables, tavern,
        return "Store.wav";                                          // trading post, war machine factory
    case 25:  // dragon utopia
        return "Dragon.wav";
    case 83:  // seer hut
        return "Quest.wav";
    case 92: case 111:  // sirens, whirlpool
        return "Danger.wav";
    default:
        return nullptr;
    }
}

}  // namespace h3::adv

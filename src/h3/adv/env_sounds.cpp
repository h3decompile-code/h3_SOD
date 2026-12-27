#include "h3/adv/env_sounds.h"

#include <cstdio>
#include <cstring>
#include <vector>

#include "h3/adv/adv_ids.h"
#include "h3/adv/terrain_cost.h"
#include "h3/av/game_sound.h"
#include "h3/game/adventure_data.h"
#include "h3/map/h3m_objects.h"
#include "h3/res/exe_image.h"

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

constexpr int32_t kWaterTerrain = kTerrainWater;  // eTerrainWater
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
using content::ObjectType;
using content::Raw;
constexpr int32_t kNothing = Raw(ObjectType::Nothing), kCreatureBank = Raw(ObjectType::CreatureBank),
                  kCreatureGenerator1 = Raw(ObjectType::CreatureGenerator1),
                  kCreatureGenerator4 = Raw(ObjectType::CreatureGenerator4), kCursedGround = Raw(ObjectType::CursedGround),
                  kGarrison = Raw(ObjectType::Garrison), kMagicPlains = Raw(ObjectType::MagicPlains1),
                  kMine = Raw(ObjectType::Mine), kTerrainVolcano = Raw(ObjectType::Volcano);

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
constexpr int32_t kBankKinds = 7;
constexpr int8_t kBankSounds[kBankKinds] = {7, 50, 19, 14, 59, 60, 23};
// The mines' sounds by resource 0..6 (wood, mercury, ore, sulfur, crystal, gems, gold).
constexpr int8_t kMineSounds[game::kResourceCount] = {24, 39, 40, 40, 47, 17, 29};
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

std::optional<int32_t> GetSoundId(const map::NewMapGame& g, int32_t x, int32_t y, int32_t z,
                                  const game::HeroTables* tables) {
    const map::MapBody& b = g.map.map.body;
    const int64_t at = (int64_t(z) * b.size + y) * b.size + x;  // NewfullMap::cell: the map's own size
    if (at < 0 || at >= int64_t(b.cells.size())) return std::nullopt;
    const map::MapCell& c = b.cells[size_t(at)];
    // The ground frame is read as a signed byte: frames 128..255 count as shore too.
    if (c.terrain == kWaterTerrain && int8_t(c.terrainSprite) < kShoreFrames) return kShoreSound;
    if (c.flags & cell_flag::kTrigger) {
        switch (c.objectType) {
        case kCreatureBank: {
            const int32_t kind = c.objectSubtype;
            return kind >= 0 && kind < kBankKinds ? int32_t(kBankSounds[kind]) : kNoEnvSound;
        }
        case kMine: {
            // The mine record of the cell's data (the whole word: getMine(m_extraInfo)).
            const std::vector<map::Mine>& mines = g.map.map.objects.mines;
            if (c.setup >= mines.size()) return std::nullopt;
            const map::Mine& mine = mines[c.setup];
            if (mine.abandoned) return kAbandonedMineSound;
            const int32_t type = int8_t(mine.type);
            return type >= 0 && type < game::kResourceCount ? int32_t(kMineSounds[type]) : kNoEnvSound;
        }
        case kGarrison:
            if (c.objectSubtype == 0) return kGarrisonSound;
            if (c.objectSubtype == 1) return kAntiMagicGarrisonSound;
            return kNoEnvSound;
        case kCreatureGenerator1: {
            // g_creatureGenerator1Types[cell subtype] (movsx word), unchecked: game::Generator1CreatureAt.
            const std::optional<int32_t> creature = game::Generator1CreatureAt(tables, c.objectSubtype);
            if (!creature) {
                // A word of the import address table: the loader writes a DLL function's address (no creature of the
                // switch) over each entry and leaves the zero terminators between the DLLs' lists (creature 0).
                if (!tables || !tables->exe || !tables->generator1Types) return std::nullopt;
                const uint32_t va = tables->generator1Types + uint32_t(c.objectSubtype) * uint32_t(sizeof(uint32_t));
                const uint8_t* word = tables->exe->At(va, sizeof(uint32_t));
                if (!word || !tables->exe->InImportTable(va, sizeof(uint32_t))) return std::nullopt;
                uint32_t v;
                std::memcpy(&v, word, sizeof v);
                if (v != 0) return kSwordsmanGeneratorSound;
                return Lookup(kGenerator1Sounds, std::size(kGenerator1Sounds), 0, kSwordsmanGeneratorSound);
            }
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
    const std::optional<int32_t> found = GetSoundId(*w.game, x, y, z, w.tables);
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

std::string PickupSampleName(int32_t drawn) {
    char name[16];
    std::snprintf(name, sizeof name, "pickup%02d.82M", drawn);
    return name;
}

void FizzleCenterSound(bool completeDrawEnabled, int whichSound, Random& rng) {
    if (!completeDrawEnabled) return;
    std::string name;
    if (whichSound == int(FizzleSound::kKillFade)) {
        name = "killfade.82M";
    } else if (whichSound == int(FizzleSound::kPickup)) {
        constexpr int32_t kFirst = 1, kLast = 7;  // pickup01..07
        // rng: GOG 0x4acbdc 0x4ac98d 0x49e1e1 0x49e98b 0x49ec99 0x49ef55 0x49f721 0x4a0e27 0x4a11f2 0x4a23bb 0x4a4143
        // 0x4a4982 0x4a4b3a 0x4a4d18 0x4a4f6f 0x4a51e6 0x4a53c6 0x4a5df4 0x4a5ff9 0x4a6663 0x4a9be0
        // (fizzleCenter and its inlined copies)
        name = PickupSampleName(rng.Range(kFirst, kLast));
    } else {
        return;
    }
    av::LaunchSample(name.c_str(), av::kNoTimeLimit, av::kSampleChannel);
}

// advManager::eventSound GOG 0x4ab410: the switch over the object types (adventureobjecttype.h's numbers).
std::optional<const char*> EventSoundName(const map::NewMapGame& g, int32_t eventId, uint32_t extraInfo) {
    using T = content::ObjectType;
    switch (content::FromRaw<T>(eventId)) {
    // not ported: launchSample GOG 0x59a590 — the caller's host plays the name (HumanTurn::eventSample).
    case T::Mine: {  // game::getMine(extraInfo)->m_guards.hasCreatures (inlined here: armyGroup::hasCreatures GOG 0x4496a0)
        const std::vector<map::Mine>& mines = g.map.map.objects.mines;
        if (extraInfo >= mines.size()) return std::nullopt;
        for (int32_t t : mines[extraInfo].guards.types)
            if (t != -1) return "mystery.wav";
        return "flagmine.wav";
    }
    case T::Flotsam: case T::LeanTo: case T::Wagon: case T::WaterWheel: case T::Windmill:
        return "Genie.wav";
    case T::Crypt: case T::WarriorsTomb:  // sepulcher (crypt), warrior's tomb
        return "Graveyard.wav";
    case T::AltarOfSacrifice: case T::PandorasBox: case T::BlackMarket: case T::Corpse: case T::Obelisk: case T::Pyramid:
    case T::DenOfThieves:  // altar, black box, black market, dead guy, obelisk, pyramid, thieves' den
        return "Mystery.wav";
    case T::CreatureBank: case T::DerelictShip: case T::Prison: case T::Shipwreck:
        return "Rogue.wav";
    case T::BorderGuard: case T::Keymaster: case T::SubterraneanGate: case T::BorderGate: case T::QuestGuard:
        return "Cavehead.wav";
    case T::Cartographer: case T::CoverOfDarkness: case T::EyeOfMagi: case T::HutOfMagi: case T::Lighthouse:
    case T::RedwoodObservatory: case T::PillarOfFire:
        return "Lighthouse.wav";
    case T::SeaChest: case T::TreasureChest:
        return "Chest.wav";
    case T::Campfire: case T::IdolOfFortune: case T::MysticalGarden:
        return "Expernce.wav";
    case T::CreatureGenerator1: case T::CreatureGenerator4: case T::Garrison: case T::HillFort: case T::RefugeeCamp:
    case T::SchoolOfWar:
        return "Military.wav";
    case T::Arena: case T::MarlettoTower: case T::MercenaryCamp:  // arena, defense tower (Marletto), mercenary camp
        return "Nomad.wav";
    case T::Artifact: case T::ShipwreckSurvivor:
        return "Treasure.wav";
    case T::SchoolOfMagic: case T::MagicSpring: case T::MagicWell:
        return "Faerie.wav";
    case T::LibraryOfEnlightenment: case T::StarAxis: case T::Scholar: case T::LearningStone: case T::TreeOfKnowledge:
    case T::University: case T::WitchHut:
        return "Gazebo.wav";
    case T::Buoy: case T::FountainOfYouth: case T::Oasis: case T::RallyFlag: case T::WateringHole:
        return "Morale.wav";
    case T::SwanPond: case T::FaerieRing: case T::FountainOfFortune: case T::Mermaid:  // swan pond: the clover field
        return "Luck.wav";
    case T::GardenOfRevelation: case T::Sanctuary:
        return "GetProtection.wav";
    case T::ShrineOfMagicIncantation: case T::ShrineOfMagicGesture: case T::ShrineOfMagicThought: case T::Temple:
        return "Temple.wav";
    case T::OceanBottle: case T::Shipyard: case T::Sign: case T::Stables: case T::Tavern: case T::TradingPost:
    case T::WarMachineFactory:
        return "Store.wav";
    case T::DragonUtopia:
        return "Dragon.wav";
    case T::SeerHut:
        return "Quest.wav";
    case T::Sirens: case T::Whirlpool:
        return "Danger.wav";
    default:
        return nullptr;
    }
}

}  // namespace h3::adv

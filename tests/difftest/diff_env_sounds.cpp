// Diff test of the adventure map's environment sounds (h3/adv/env_sounds.h) against the image (GOG only):
// advManager::getSoundId 0x418620 for every cell of the sampled user maps and for one cell rewritten through every
// object type, subtype and boundary value (ground frames 20/21/127/128, mines and dwellings at the ends of their
// tables); then random runs of setEnvironmentOrigin 0x4183d0 (with insertSound 0x418c10 and checkLoadSample inlined)
// and trimLoopingSounds 0x41a1e0 over a fresh slot state. The image's sound manager and resource manager are trapped:
// stopSample, modifySample, memorySample, ResourceManager::GetSample and the samples' virtual dispose record what they get (a fake
// sample per sound id), and the port's EnvSoundHost records the same; the logs, the slots, the touched bits, the cache
// and the samples' fields must agree. Also the tables: the looping samples' names, the volumes, the first dwellings'
// creatures.
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <map>
#include <random>
#include <string>
#include <vector>

#include "difftest/advmap_stand.h"
#include "difftest/h3m_objects_stand.h"
#include "difftest/newmap_stand.h"
#include "difftest/ref_image.h"
#include "difftest/ui_stand.h"
#include "h3/adv/env_sounds.h"
#include "h3/adv/pathfinder.h"
#include "h3/game/adventure_data.h"
#include "h3/res/gzip.h"
#include "test.h"

using namespace h3::adv;

namespace {

constexpr uint32_t kGetSoundId = 0x418620, kSetEnvironmentOrigin = 0x4183d0, kTrimLoopingSounds = 0x41a1e0;
constexpr uint32_t kStopSample = 0x599e80, kModifySample = 0x599f40, kMemorySample = 0x59a210;
constexpr uint32_t kGetSample = 0x55c720;
constexpr uint32_t kSoundManager = 0x6993c4, kSoundVolume = 0x698764, kHighMemBuffer = 0x67f570;
constexpr uint32_t kMapWidth = 0x6783c8, kMapHeight = 0x6783cc;
constexpr uint32_t kNames = 0x65f794, kVolumes = 0x63a64c, kGenerator1Types = 0x63d570;
constexpr uint32_t kTouched = 0x224, kSlots = 0x228, kLooped = 0x248;
constexpr uint32_t kCellSize = 0x26;

// The fake samples: 0x34 bytes each (memSample at +0x1c: the handle, data, size, channel +0x28, volume +0x2c,
// looping +0x30); the handle is 0x5000 + id.
alignas(4) uint8_t g_fake[kEnvSoundCount][0x34];
std::vector<std::string> g_refLog;

int IdOfHandle(uint32_t h) { return h >= 0x5000 && h < 0x5000 + kEnvSoundCount ? int(h - 0x5000) : -1; }
int IdOfSample(const void* p) {
    for (int i = 0; i < kEnvSoundCount; ++i)
        if (p == g_fake[i]) return i;
    return -1;
}
uint32_t U32(const uint8_t* p) {
    uint32_t v;
    std::memcpy(&v, p, 4);
    return v;
}

void __fastcall RefStop(void*, void*, uint32_t handle) { g_refLog.push_back("stop " + std::to_string(IdOfHandle(handle))); }
void __fastcall RefModify(void*, void*, uint32_t handle, int function, int32_t value) {
    g_refLog.push_back("modify " + std::to_string(IdOfHandle(handle)) + " " + std::to_string(int16_t(function)) + " " +
                       std::to_string(value));
}
uint32_t __fastcall RefMemory(void*, void*, uint8_t* sample) {
    const int id = IdOfSample(sample);
    g_refLog.push_back("play " + std::to_string(id) + " " + std::to_string(int32_t(U32(sample + 0x2c))) + " " +
                       std::to_string(int32_t(U32(sample + 0x30))) + " " + std::to_string(int32_t(U32(sample + 0x28))));
    return U32(sample + 0x1c);
}
// sample's vtable: slot 1 is dispose (trimLoopingSounds calls it virtually).
void __fastcall RefDispose(void* sample, void*) { g_refLog.push_back("dispose " + std::to_string(IdOfSample(sample))); }
const void* g_fakeVtable[4] = {nullptr, reinterpret_cast<const void*>(&RefDispose), nullptr, nullptr};

void* __fastcall RefGetSample(const char* name) {
    for (int i = 0; i < kEnvSoundCount; ++i) {
        if (std::strcmp(name, kLoopingSoundNames[size_t(i)]) == 0) {
            std::memset(g_fake[i], 0, sizeof g_fake[i]);
            const uint32_t h = 0x5000 + uint32_t(i);
            std::memcpy(g_fake[i] + 0x1c, &h, 4);
            const uint32_t vt = uint32_t(uintptr_t(g_fakeVtable));
            std::memcpy(g_fake[i], &vt, 4);
            g_refLog.push_back("load " + std::to_string(i));
            return g_fake[i];
        }
    }
    g_refLog.push_back(std::string("load ? ") + name);
    return nullptr;
}

class Host : public EnvSoundHost {
public:
    std::vector<std::string> log;
    void StopSample(int32_t id) override { log.push_back("stop " + std::to_string(id)); }
    void ModifySample(int32_t id, int function, int32_t value) override {
        log.push_back("modify " + std::to_string(id) + " " + std::to_string(function) + " " + std::to_string(value));
    }
    EnvSounds* s = nullptr;
    void MemorySample(int32_t id) override {
        log.push_back("play " + std::to_string(id) + " " + std::to_string(s->volume[size_t(id)]) + " " +
                      std::to_string(s->looping[size_t(id)]) + " " + std::to_string(s->channel[size_t(id)]));
    }
    bool LoadSample(int32_t id) override {
        log.push_back("load " + std::to_string(id));
        return true;
    }
    void DisposeSample(int32_t id) override { log.push_back("dispose " + std::to_string(id)); }
};

// The image's slot state and cache against ours ("" or the first difference).
std::string CompareState(const uint8_t* adv, const EnvSounds& s) {
    if (int32_t(U32(adv + kTouched)) != s.touched) return "touched";
    for (int i = 0; i < kEnvSoundSlots; ++i) {
        if (int32_t(U32(adv + kSlots + 8 * i)) != s.slots[size_t(i)].soundId) return "slot id " + std::to_string(i);
        if (int32_t(U32(adv + kSlots + 8 * i + 4)) != s.slots[size_t(i)].priority) return "slot priority " + std::to_string(i);
    }
    for (int i = 0; i < kEnvSoundCount; ++i) {
        const uint32_t p = U32(adv + kLooped + 4 * i);
        if ((p != 0) != s.loaded[size_t(i)]) return "cache " + std::to_string(i);
        if (!p) continue;
        const uint8_t* f = reinterpret_cast<const uint8_t*>(uintptr_t(p));
        if (int32_t(U32(f + 0x2c)) != s.volume[size_t(i)] || int32_t(U32(f + 0x30)) != s.looping[size_t(i)] ||
            int32_t(U32(f + 0x28)) != s.channel[size_t(i)])
            return "sample fields " + std::to_string(i);
    }
    return "";
}

}  // namespace

TEST(Diff_EnvSounds) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    int bad = 0;
    auto fail = [&](const std::string& what) {
        if (bad++ < 10) test::Fail(__FILE__, __LINE__, what);
    };
    // The tables.
    for (int i = 0; i < kEnvSoundCount; ++i) {
        const char* theirs = reinterpret_cast<const char*>(uintptr_t(U32(reinterpret_cast<const uint8_t*>(uintptr_t(kNames + 4 * i)))));
        if (std::strcmp(theirs, kLoopingSoundNames[size_t(i)]) != 0) fail("looping sound name " + std::to_string(i));
    }
    for (int i = 0; i < 8; ++i)
        if (uistand::At<int32_t>(kVolumes + 4 * i) != kEnvSoundVolumes[size_t(i)]) fail("volume " + std::to_string(i));
    for (int i = 0; i < h3::game::kDwellingSubtypeCount; ++i)
        if (uistand::At<int32_t>(kGenerator1Types + 4 * i) != h3::game::kDwellingCreatures[i])
            fail("g_creatureGenerator1Types " + std::to_string(i));

    const std::string gameDir = test::OriginalDir();
    const std::vector<std::filesystem::path> maps = h3mtest::MapFiles(gameDir);
    if (maps.empty()) SKIP("no maps");
    nmtest::Stand s;
    if (!s.ok) SKIP("no game data");
    nmtest::Session session(s);

    alignas(4) uint8_t soundManager[0x100] = {};
    std::vector<std::unique_ptr<uistand::BytePatch>> patches;
    patches.push_back(std::make_unique<uistand::BytePatch>(kStopSample, uistand::Jump(kStopSample, reinterpret_cast<const void*>(&RefStop))));
    patches.push_back(std::make_unique<uistand::BytePatch>(kModifySample, uistand::Jump(kModifySample, reinterpret_cast<const void*>(&RefModify))));
    patches.push_back(std::make_unique<uistand::BytePatch>(kMemorySample, uistand::Jump(kMemorySample, reinterpret_cast<const void*>(&RefMemory))));
    patches.push_back(std::make_unique<uistand::BytePatch>(kGetSample, uistand::Jump(kGetSample, reinterpret_cast<const void*>(&RefGetSample))));
    advstand::SavedGlobal savedSm(kSoundManager, 4), savedVolume(kSoundVolume, 4), savedHigh(kHighMemBuffer, 4),
        savedW(kMapWidth, 4), savedH(kMapHeight, 4);
    uistand::At<uint32_t>(kSoundManager) = uint32_t(uintptr_t(soundManager));

    uint8_t* adv = s.adv.data();
    const std::vector<uint8_t> savedAdvSounds(adv + kTouched, adv + kLooped + 4 * kEnvSoundCount);
    h3::map::NewMapGame game;
    std::map<std::string, int> skipped;
    int mapsRun = 0, cells = 0, sounds = 0, synthetic = 0, refusedSynthetic = 0, runs = 0, calls = 0, refusedRuns = 0;
    std::map<int32_t, int> seenSounds;
    for (size_t mi = 0; mi < maps.size() && bad < 10; ++mi) {
        h3::res::GzReader gz;
        if (!gz.Open(maps[mi].string())) continue;
        const std::string name = maps[mi].filename().string();
        nmtest::MapRun run(s, session, game, mi, name, gz.Data());
        if (run.Run() != nmtest::MapRun::kRan) {
            ++skipped["newMap not run"];
            continue;
        }
        if (!run.Compare(false).empty()) {
            ++skipped["newMap differs"];
            continue;
        }
        ++mapsRun;
        h3::map::MapBody& body = game.map.map.body;
        const int size = body.size, levels = body.underground ? 2 : 1;
        uistand::At<int32_t>(kMapWidth) = size;
        uistand::At<int32_t>(kMapHeight) = size;
        uint8_t* fm = reinterpret_cast<uint8_t*>(uintptr_t(U32(adv + 0x5c)));
        uint8_t* refCells = reinterpret_cast<uint8_t*>(uintptr_t(U32(fm + 0xd0)));

        // Every cell.
        auto compareCell = [&](int x, int y, int z, const std::string& what) {
            const std::optional<int32_t> mine = GetSoundId(game, x, y, z, &s.tables);
            if (!mine) return false;
            const int32_t theirs = ref::CallThis<int32_t>(kGetSoundId, static_cast<void*>(adv), x, y, z);
            if (theirs != *mine)
                fail(name + " " + what + " (" + std::to_string(x) + ", " + std::to_string(y) + ", " + std::to_string(z) +
                     "): image " + std::to_string(theirs) + ", port " + std::to_string(*mine));
            return true;
        };
        for (int z = 0; z < levels; ++z)
            for (int y = 0; y < size; ++y)
                for (int x = 0; x < size; ++x) {
                    if (!compareCell(x, y, z, "cell")) {
                        fail(name + ": a real cell refused");
                        continue;
                    }
                    ++cells;
                    const int32_t id = *GetSoundId(game, x, y, z);
                    if (id != kNoEnvSound) ++sounds;
                    ++seenSounds[id];
                }

        // One cell rewritten (only on the first maps: the values do not depend on the map).
        if (mapsRun <= 2) {
            uint8_t* rc = refCells;
            h3::map::MapCell& mc = body.cells[0];
            uint8_t savedRef[kCellSize];
            std::memcpy(savedRef, rc, kCellSize);
            const h3::map::MapCell savedMine = mc;
            auto set = [&](uint32_t setup, uint8_t terrain, uint8_t sprite, uint16_t flags, int32_t type, int16_t sub) {
                mc.setup = setup, mc.terrain = terrain, mc.terrainSprite = sprite, mc.flags = flags;
                mc.objectType = type, mc.objectSubtype = sub;
                std::memcpy(rc, &setup, 4);
                rc[4] = terrain, rc[5] = sprite;
                std::memcpy(rc + 0xc, &flags, 2);
                std::memcpy(rc + 0x1e, &type, 4);
                std::memcpy(rc + 0x22, &sub, 2);
            };
            const uint32_t mines = uint32_t(game.map.map.objects.mines.size());
            const std::vector<int16_t> subs = {-32768, -1, 0, 1, 2, 6, 7, 8, 79, 80, 255, 32767};
            const std::vector<int32_t> types = [] {
                std::vector<int32_t> t;
                for (int i = -2; i < 260; ++i) t.push_back(i);
                t.push_back(0x10000 + 53);  // the type is read as a whole word
                t.push_back(-1000);
                return t;
            }();
            for (const int32_t type : types)
                for (const int16_t sub : subs)
                    for (const uint16_t flags : {uint16_t(0), uint16_t(0x1000), uint16_t(0xefff), uint16_t(0xffff)})
                        for (const uint32_t setup : {0u, mines ? mines - 1 : 0u, mines, 0x40000000u}) {
                            if (type != 53 && setup != 0) continue;
                            set(setup, 0, 0, flags, type, sub);
                            ++synthetic;
                            if (!compareCell(0, 0, 0, "synthetic type " + std::to_string(type) + " sub " +
                                                          std::to_string(sub) + " flags " + std::to_string(flags)))
                                ++refusedSynthetic;
                        }
            for (const uint8_t terrain : {uint8_t(0), uint8_t(7), uint8_t(8), uint8_t(9), uint8_t(255)})
                for (const uint8_t sprite : {uint8_t(0), uint8_t(20), uint8_t(21), uint8_t(127), uint8_t(128), uint8_t(255)})
                    for (const int32_t type : {0, 53, 158, 112}) {
                        set(0, terrain, sprite, type == 112 ? 0x1000 : 0, type, 0);
                        ++synthetic;
                        if (!compareCell(0, 0, 0, "synthetic terrain")) ++refusedSynthetic;
                    }
            // Every first-dwelling subtype and every mine with each of its kinds and the abandoned flag.
            for (int16_t sub = 0; sub < 80; ++sub) {
                set(0, 0, 0, 0x1000, 17, sub);
                ++synthetic;
                compareCell(0, 0, 0, "dwelling subtype " + std::to_string(sub));
            }
            // ADV-F33: every int16 subtype of a first dwelling (g_creatureGenerator1Types read past its 80 entries, the
            // exe's code and .rdata around it); none may be refused.
            if (mapsRun == 1)
                for (int32_t sub = -32768; sub <= 32767; ++sub) {
                    set(0, 0, 0, 0x1000, 17, int16_t(sub));
                    ++synthetic;
                    if (!compareCell(0, 0, 0, "dwelling subtype " + std::to_string(sub)))
                        fail("dwelling subtype " + std::to_string(sub) + " refused");
                }
            if (mines) {
                uint8_t* refMine = reinterpret_cast<uint8_t*>(uintptr_t(U32(s.ls->g + 0x4e38c)));
                h3::map::Mine& m0 = game.map.map.objects.mines[0];
                const h3::map::Mine savedMine0 = m0;
                const uint8_t savedType = refMine[1], savedAbandoned = refMine[2];
                for (int type = -2; type < 260; ++type)
                    for (const uint8_t abandoned : {uint8_t(0), uint8_t(1), uint8_t(255)}) {
                        m0.type = uint8_t(type), m0.abandoned = abandoned;
                        refMine[1] = uint8_t(type), refMine[2] = abandoned;
                        set(0, 0, 0, 0x1000, 53, 0);
                        ++synthetic;
                        compareCell(0, 0, 0, "mine type " + std::to_string(type));
                    }
                m0 = savedMine0;
                refMine[1] = savedType, refMine[2] = savedAbandoned;
            }
            std::memcpy(rc, savedRef, kCellSize);
            mc = savedMine;
        }

        // Runs of setEnvironmentOrigin and trimLoopingSounds.
        std::mt19937 r(uint32_t(mi * 31 + 7));
        const int runCount = test::Full() ? 6 : 3;
        for (int k = 0; k < runCount && bad < 10; ++k) {
            ++runs;
            EnvSounds st;
            Host host;
            host.s = &st;
            std::memset(adv + kTouched, 0, 4);
            for (int i = 0; i < kEnvSoundSlots; ++i) {
                const int32_t id = -1, pr = kEnvSlotIdle;
                std::memcpy(adv + kSlots + 8 * i, &id, 4);
                std::memcpy(adv + kSlots + 8 * i + 4, &pr, 4);
            }
            std::memset(adv + kLooped, 0, 4 * kEnvSoundCount);
            g_refLog.clear();
            EnvSoundWorld w;
            w.game = &game;
            w.mapWidth = w.mapHeight = size;
            w.host = &host;
            for (int step = 0; step < 40 && bad < 10; ++step) {
                w.playSounds = r() % 10 != 0;
                w.soundVolume = r() % 10 != 0 ? int32_t(r() % 10) : 0;
                static const int32_t kHigh[] = {5, 0, -100, 99, 100, 250, 1000, 7000};
                w.highMemBuffer = kHigh[r() % 8];
                std::memcpy(soundManager + 0x84, &w.playSounds, 4);
                uistand::At<int32_t>(kSoundVolume) = w.soundVolume;
                uistand::At<int32_t>(kHighMemBuffer) = w.highMemBuffer;
                ++calls;
                if (r() % 6 == 0) {
                    const int32_t maxSounds = int32_t(r() % 74) - 2;
                    TrimLoopingSounds(w, st, maxSounds);
                    ref::CallThis<void>(kTrimLoopingSounds, static_cast<void*>(adv), maxSounds);
                } else {
                    int x = int(r() % uint32_t(size + 8)) - 4, y = int(r() % uint32_t(size + 8)) - 4;
                    int z = int(r() % uint32_t(levels));
                    if (r() % 12 == 0) x = -1;
                    if (r() % 150 == 0) z = levels;  // a level past the map: refused below when a cell is read
                    const int32_t reset = r() % 3 == 0;
                    const uint32_t point = MakePoint(x, y, z);
                    EnvSounds before = st;
                    const size_t mark = host.log.size();
                    if (SetEnvironmentOrigin(w, st, PointX(point), PointY(point), PointZ(point), reset) != 0) {
                        ++refusedRuns;
                        st = before;
                        host.log.resize(mark);
                        break;  // the image would read past the cells: the run ends here
                    }
                    ref::CallThis<void>(kSetEnvironmentOrigin, static_cast<void*>(adv), point, reset);
                }
                if (host.log != g_refLog) {
                    size_t d = 0;
                    while (d < host.log.size() && d < g_refLog.size() && host.log[d] == g_refLog[d]) ++d;
                    fail(name + " run " + std::to_string(k) + " step " + std::to_string(step) + ": the calls differ at " +
                         std::to_string(d) + ": image '" + (d < g_refLog.size() ? g_refLog[d] : "-") + "', port '" +
                         (d < host.log.size() ? host.log[d] : "-") + "'");
                    break;
                }
                const std::string diff = CompareState(adv, st);
                if (!diff.empty()) {
                    fail(name + " run " + std::to_string(k) + " step " + std::to_string(step) + ": " + diff);
                    break;
                }
            }
        }
    }
    std::memcpy(adv + kTouched, savedAdvSounds.data(), savedAdvSounds.size());
    patches.clear();
    std::printf("  maps %d, cells %d (with a sound %d, %zu distinct results), synthetic cells %d (refused %d), runs %d "
                "with %d calls (ended by a refusal %d)\n",
                mapsRun, cells, sounds, seenSounds.size(), synthetic, refusedSynthetic, runs, calls, refusedRuns);
    for (const auto& [why, n] : skipped) std::printf("  skipped (%s): %d\n", why.c_str(), n);
    CHECK_EQ(bad, 0);
    CHECK(mapsRun > 0);
}

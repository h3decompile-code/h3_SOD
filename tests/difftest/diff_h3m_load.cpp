// Diff test of the whole map read (h3/map/h3m_load.*, spec re/notes/h3m.md §3, §4): game::loadMap end to end on the
// test maps — the header, the data before the map body, the cells, templates, objects, events, the random dwellings
// resolved and the objects placed — against the image's own loadMap in a game object made by the game constructor,
// with the objects.txt library loaded on both sides. Each map starts from the same state on both sides (a fresh
// scenario state, the lobby, mapKind); the template DEFs carry over between maps, as NewfullMap+0x20 does.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "difftest/h3m_load_stand.h"
#include "difftest/h3m_stand.h"
#include "h3/res/gzip.h"
#include "test.h"

using namespace h3::map;
using namespace h3mtest;

TEST(Diff_H3m_LoadMap) {
    const std::string game = test::OriginalDir();
    const std::vector<std::filesystem::path> maps = MapFiles(game);
    if (maps.empty()) SKIP("no maps");
    MapStand st(game);
    LoadMapStand ls(st);
    CHECK(ls.Ready());

    int bad = 0, read = 0, compared = 0, failed = 0;
    size_t objects = 0, events = 0, cells = 0, draws = 0, templates = 0, dwellings = 0, randomDwellings = 0, rumors = 0;
    std::vector<std::string> skips;
    for (size_t mi = 0; mi < maps.size(); ++mi) {
        h3::res::GzReader gz;
        if (!gz.Open(maps[mi].string())) continue;
        const std::string name = maps[mi].filename().string();
        ++read;
        std::string diff;
        const LoadMapStand::Result r = ls.Load(gz.Data(), mi, uint32_t(mi * 7717 + 11), &diff);
        if (r == LoadMapStand::Result::NotReproduced) {
            skips.push_back(name);
            continue;
        }
        if (r == LoadMapStand::Result::Different) {
            if (bad++ < 8) test::Fail(__FILE__, __LINE__, name + ": " + diff);
            continue;
        }
        if (r == LoadMapStand::Result::Failed) {
            ++failed;
            continue;
        }
        ++compared;
        const MapObjects& s = ls.ours.map.objects;
        objects += s.objects.size();
        events += ls.ours.map.events.size();
        cells += ls.ours.map.body.cells.size();
        for (const MapCell& c : ls.ours.map.body.cells) draws += c.draws.size();
        templates += s.templates.size();
        dwellings += s.dwellings.size();
        randomDwellings += s.randomDwellings.size();
        rumors += ls.ours.scenario.rumors.size();
    }
    std::printf("  %d maps: %d loaded and compared, %d with loadMap false on both sides, %zu not reproduced\n"
                "  %zu objects, %zu templates, %zu cells (%zu drawing records), %zu events, %zu rumors, %zu generators "
                "(%zu random dwellings)\n",
                read, compared, failed, skips.size(), objects, templates, cells, draws, events, rumors, dwellings,
                randomDwellings);
    for (const std::string& n : skips) std::printf("  not reproduced: %s\n", n.c_str());
    CHECK_EQ(bad, 0);
}

// The map cut at every read site of the image's loadMap (read_sites.h): the image's reads of a whole load are logged
// with their call sites and callers, then the map is cut where the first read of each site (per caller chain)
// starts, so every reader's short-read exit and its callers' checks run on both sides; results, file positions and
// (where both succeed) the whole loaded state must agree. The smallest maps (a load's time grows with the map) plus
// a few spread over the list.
TEST(Diff_H3m_CutAtReads) {
    const std::string game = test::OriginalDir();
    std::vector<std::filesystem::path> maps = MapFiles(game);
    if (maps.empty()) SKIP("no maps");
    if (readsites::CutAll()) {  // GF-IO-07: every map on disk (MapFiles takes every 8th without H3_FULL)
        maps.clear();
        std::error_code ec;
        for (auto it = std::filesystem::recursive_directory_iterator(game + "/Maps", ec);
             !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec))
            if (it->is_regular_file() && _stricmp(it->path().extension().string().c_str(), ".h3m") == 0)
                maps.push_back(it->path());
    }
    {
        std::vector<std::filesystem::path> bySize = maps;
        std::error_code ec;
        std::stable_sort(bySize.begin(), bySize.end(), [&](const auto& a, const auto& b) {
            return std::filesystem::file_size(a, ec) < std::filesystem::file_size(b, ec);
        });
        const size_t small = readsites::CutAll() ? bySize.size() : test::Full() ? 40 : 12,
                     spread = readsites::CutAll() ? 0 : test::Full() ? 40 : 12;
        std::vector<std::filesystem::path> some(bySize.begin(), bySize.begin() + std::ptrdiff_t(std::min(small, bySize.size())));
        for (size_t i = 0; i < spread && !maps.empty(); ++i) some.push_back(maps[(i * 7919 + 3) % maps.size()]);
        maps = some;
    }
    MapStand st(game);
    LoadMapStand ls(st);
    CHECK(ls.Ready());
    int bad = 0, cases = 0, same = 0, failed = 0, notReproduced = 0, logged = 0;
    readsites::Seen seen;
    for (size_t mi = 0; mi < maps.size(); ++mi) {
        h3::res::GzReader gz;
        if (!gz.Open(maps[mi].string())) continue;
        const std::vector<uint8_t> bytes = gz.Data();
        const std::string name = maps[mi].filename().string();
        std::vector<readsites::ReadAt> log;
        std::string diff;
        ls.readLog = &log;
        const LoadMapStand::Result whole = ls.Load(bytes, mi, uint32_t(mi * 7717 + 11), &diff);
        ls.readLog = nullptr;
        if (whole == LoadMapStand::Result::NotReproduced) continue;
        if (whole == LoadMapStand::Result::Different) {
            if (bad++ < 8) test::Fail(__FILE__, __LINE__, name + " whole: " + diff);
            continue;
        }
        ++logged;
        if (test::Full() || readsites::CutAll()) seen.clear();
        for (size_t cut : readsites::CutPositions(log, bytes.size(), seen)) {
            const std::vector<uint8_t> d(bytes.begin(), bytes.begin() + std::ptrdiff_t(cut));
            ++cases;
            const LoadMapStand::Result r = ls.Load(d, mi + cut, uint32_t(mi * 7717 + 11 + cut), &diff);
            switch (r) {
            case LoadMapStand::Result::Same: ++same; break;
            case LoadMapStand::Result::Failed: ++failed; break;
            case LoadMapStand::Result::NotReproduced: ++notReproduced; break;
            case LoadMapStand::Result::Different:
                if (bad++ < 8) test::Fail(__FILE__, __LINE__, name + " cut at " + std::to_string(cut) + ": " + diff);
                break;
            }
        }
    }
    std::printf("  %zu maps (%d logged), %d cuts: %d loaded alike, %d failed on both sides, %d not reproduced\n",
                maps.size(), logged, cases, same, failed, notReproduced);
    CHECK_EQ(bad, 0);
    CHECK(cases > 0);
}

namespace {

// The image's loadMap may fault on a value no shipped map has: the load is guarded (no C++ objects in this frame), a
// fault is reported as a difference to fix.
bool GuardedLoad(LoadMapStand& ls, const std::vector<uint8_t>& bytes, size_t variant, uint32_t seed, std::string* diff,
                 LoadMapStand::Result* out) {
    __try {
        *out = ls.Load(bytes, variant, seed, diff);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// The smallest maps (a load's time grows with the map): `n` of them.
std::vector<std::filesystem::path> SmallestMaps(const std::string& game, size_t n) {
    std::vector<std::filesystem::path> maps = MapFiles(game);
    std::error_code ec;
    std::stable_sort(maps.begin(), maps.end(), [&](const auto& a, const auto& b) {
        return std::filesystem::file_size(a, ec) < std::filesystem::file_size(b, ec);
    });
    if (maps.size() > n) maps.resize(n);
    return maps;
}

enum class MapFuzz { Values, Strings };

// GF-IO-06 / GF-IO-08 on maps: each small map's whole load logged (read_sites.h), then each read site's field changed
// (MapFuzz::Values: the value ladder of its width; MapFuzz::Strings: each string field's length ladder, the body
// resized) and the changed map loaded on both sides: result, file position and (both true) the whole loaded state
// compared, as Diff_H3m_CutAtReads does.
void RunMapFuzz(MapFuzz kind) {
    const std::string game = test::OriginalDir();
    const std::vector<std::filesystem::path> maps = SmallestMaps(game, 12);
    if (maps.empty()) SKIP("no maps");
    MapStand st(game);
    LoadMapStand ls(st);
    CHECK(ls.Ready());
    int bad = 0, cases = 0, same = 0, failed = 0, notReproduced = 0, faulted = 0;
    std::map<uint32_t, int> notReproducedBySite;
    readsites::Seen seen;
    const size_t every = test::Full() ? 1 : 8;  // the sample: every 8th mutation
    for (size_t mi = 0; mi < maps.size(); ++mi) {
        h3::res::GzReader gz;
        if (!gz.Open(maps[mi].string())) continue;
        const std::vector<uint8_t> bytes = gz.Data();
        const std::string name = maps[mi].filename().string();
        std::vector<readsites::ReadAt> log;
        std::string diff;
        ls.readLog = &log;
        const LoadMapStand::Result whole = ls.Load(bytes, mi, uint32_t(mi * 7717 + 11), &diff);
        ls.readLog = nullptr;
        if (whole != LoadMapStand::Result::Same) continue;
        const size_t phase = mi % every;
        auto keep = [&](size_t i) { return i % every == phase; };
        const std::vector<readsites::Mutation> muts = kind == MapFuzz::Values
                                                          ? readsites::ValueMutations(log, bytes, seen, keep)
                                                          : readsites::StringMutations(log, bytes, 4, seen, keep);
        for (const readsites::Mutation& m : muts) {
            const std::vector<uint8_t> d = m.Apply(bytes);
            ++cases;
            LoadMapStand::Result r{};
            if (!GuardedLoad(ls, d, mi + m.pos, uint32_t(mi * 7717 + 11 + m.pos), &diff, &r)) {
                ++faulted;
                if (bad++ < 8) test::Fail(__FILE__, __LINE__, name + " " + m.what + ": the image's loadMap faulted");
                continue;
            }
            switch (r) {
            case LoadMapStand::Result::Same: ++same; break;
            case LoadMapStand::Result::Failed: ++failed; break;
            case LoadMapStand::Result::NotReproduced: {
                ++notReproduced;
                const size_t at = m.what.find("site 0x");
                ++notReproducedBySite[at == std::string::npos ? 0 : uint32_t(std::strtoul(m.what.c_str() + at + 5, nullptr, 16))];
                break;
            }
            case LoadMapStand::Result::Different:
                if (bad++ < 8) test::Fail(__FILE__, __LINE__, name + " " + m.what + ": " + diff);
                break;
            }
        }
    }
    std::printf("  %zu maps, %zu site chains, %d changed loads (every %zu): %d loaded alike, %d failed on both sides, "
                "%d not reproduced, %d image faults\n",
                maps.size(), seen.size(), cases, every, same, failed, notReproduced, faulted);
    for (const auto& [site, n] : notReproducedBySite) std::printf("  not reproduced at site 0x%x: %d\n", site, n);
    CHECK_EQ(bad, 0);
    NEED_AT_LEAST("cases", cases, 1);
}

}  // namespace

// GF-IO-06: the map field fuzzer driven by the read-site log (every 8th mutation; H3_FULL all).
TEST(Diff_H3m_FieldFuzz) { RunMapFuzz(MapFuzz::Values); }

// GF-IO-08 (maps): the string length ladder over every string field of the small maps (readString's 4-byte length).
TEST(Diff_H3m_StringLadder) { RunMapFuzz(MapFuzz::Strings); }

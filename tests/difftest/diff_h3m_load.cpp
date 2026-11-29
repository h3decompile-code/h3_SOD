// Diff test of the whole map read (h3/map/h3m_load.*, spec re/notes/h3m.md §3, §4): game::loadMap end to end on the
// test maps — the header, the data before the map body, the cells, templates, objects, events, the random dwellings
// resolved and the objects placed — against the image's own loadMap in a game object made by the game constructor,
// with the objects.txt library loaded on both sides. Each map starts from the same state on both sides (a fresh
// scenario state, the lobby, mapKind); the template DEFs carry over between maps, as NewfullMap+0x20 does.
#include <algorithm>
#include <filesystem>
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
    {
        std::vector<std::filesystem::path> bySize = maps;
        std::error_code ec;
        std::stable_sort(bySize.begin(), bySize.end(), [&](const auto& a, const auto& b) {
            return std::filesystem::file_size(a, ec) < std::filesystem::file_size(b, ec);
        });
        const size_t small = test::Full() ? 40 : 12, spread = test::Full() ? 40 : 12;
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
        if (test::Full()) seen.clear();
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

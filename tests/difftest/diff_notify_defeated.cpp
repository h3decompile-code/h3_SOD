// Diff test of the quests' bookkeeping after a battle with a human side (advManager::doCombat's tail,
// h3/adv/object_visit.h): NewfullMap::notifyHeroDefeated(heroId, player) GOG 0x505d20 and
// NewfullMap::notifyMonsterDefeated(point, player) GOG 0x505d60. On the test maps game::newMap runs on both sides
// (newmap_stand.h); when both hold the same game, calls with the quests' own heroes and monster positions, other
// heroes and points and players -1..7 run on both sides, each followed by the whole game compare (MapRun::Compare).
#include <cstdio>
#include <filesystem>
#include <map>
#include <random>
#include <string>
#include <vector>

#include "difftest/h3m_objects_stand.h"
#include "difftest/newmap_stand.h"
#include "h3/adv/object_visit.h"
#include "h3/res/gzip.h"
#include "test.h"

using namespace h3::map;

namespace {

constexpr ref::Addr kNotifyHeroDefeated = {0x506370, 0};     // thiscall NewfullMap::notifyHeroDefeated(id, player)
constexpr ref::Addr kNotifyMonsterDefeated = {0x5063b0, 0};  // thiscall NewfullMap::notifyMonsterDefeated(point, player)

}  // namespace

TEST(Diff_NotifyDefeated) {
    const std::string gameDir = test::OriginalDir();
    const std::vector<std::filesystem::path> maps = h3mtest::MapFiles(gameDir);
    if (maps.empty()) SKIP("no maps");
    nmtest::Stand s;
    if (!s.ok) SKIP("no game data");
    nmtest::Session session(s);
    if (!session.Ok()) {
        test::Fail(__FILE__, __LINE__, "the session");
        return;
    }
    uint8_t* g = s.ls->g;
    void* fullMap = g + h3mtest::o::kFullMap;
    NewMapGame game;
    int bad = 0, maps0 = 0, heroCalls = 0, monsterCalls = 0, heroQuests = 0, monsterQuests = 0, marked = 0;
    std::map<std::string, int> skipped;
    for (size_t mi = 0; mi < maps.size(); ++mi) {
        h3::res::GzReader gz;
        if (!gz.Open(maps[mi].string())) continue;
        const std::string name = maps[mi].filename().string();
        nmtest::MapRun run(s, session, game, mi, name, gz.Data());
        const nmtest::MapRun::Status st = run.Run();
        if (st != nmtest::MapRun::kRan) {
            ++skipped[st == nmtest::MapRun::kNotLoaded ? "not loaded" : "newMap not run or not reproduced"];
            continue;
        }
        if (!run.Compare(true).empty()) {
            ++skipped["newMap differs"];
            continue;
        }
        std::vector<int32_t> heroes;
        std::vector<uint32_t> points;
        for (const Quest& q : game.map.map.objects.quests) {
            if (q.type == 3) heroes.push_back(int32_t(q.target));
            if (q.type == 4) points.push_back(q.target);
        }
        heroQuests += int(heroes.size());
        monsterQuests += int(points.size());
        if (heroes.empty() && points.empty()) continue;
        ++maps0;
        std::mt19937 r(uint32_t(mi * 104729 + 17));
        std::string where;
        const int ops = test::Full() ? 40 : 16;
        for (int op = 0; op < ops && where.empty(); ++op) {
            // The players doCombat passes are heroes' owners (0..7) or -1; the model keeps the defeat mask in a byte
            // as the save's quest record does.
            const int32_t player = int32_t(r() % 9) - 1;
            const bool heroCall = points.empty() || (!heroes.empty() && r() % 2 == 0);
            if (heroCall) {
                const int32_t id = r() % 4 ? heroes[r() % heroes.size()] : int32_t(r() % 156);
                ref::CallThis<void>(kNotifyHeroDefeated, fullMap, id, player);
                h3::adv::NotifyHeroDefeated(game, id, player);
                ++heroCalls;
                marked += player >= 0;
            } else {
                uint32_t point = points[r() % points.size()];
                if (r() % 4 == 0) point ^= 1u << (r() % 30);
                ref::CallThis<void>(kNotifyMonsterDefeated, fullMap, point, player);
                h3::adv::NotifyMonsterDefeated(game, point, player);
                ++monsterCalls;
            }
            const std::string d = run.Compare(false);
            if (!d.empty())
                where = name + ": op " + std::to_string(op) + (heroCall ? " (hero)" : " (monster)") + ": " + d;
        }
        if (!where.empty() && bad++ < 10) test::Fail(__FILE__, __LINE__, where);
    }
    std::printf("  %d maps with hero/monster quests (%d / %d quests); %d notifyHeroDefeated (%d with a player), %d "
                "notifyMonsterDefeated\n",
                maps0, heroQuests, monsterQuests, heroCalls, marked, monsterCalls);
    for (const auto& [why, count] : skipped) std::printf("  skipped (%s): %d\n", why.c_str(), count);
}

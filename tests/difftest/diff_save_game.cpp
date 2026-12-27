// game::save 0x4be0b0 (0x4be1b0) against ours (h3/save/save_game.h):
//  - Diff_SaveGame_UserSaves: every user save (.GM1 ...) is decompressed, read back into a SaveGameState
//    (save_read.h) and written again: the same bytes; the CRC in the file's trailer locates the last NULL write (an
//    empty vector without a buffer), and our writes fed to GzWriter("wb6+") with that one NULL give the file itself;
//  - Diff_SaveGame_UserSavesImage: the states of the test saves laid out as the image's game object: the image's
//    game::save writes what ours writes;
//  - Diff_SaveGame_Synthetic: random states (every quest and record type, campaigns, odd counts and strings) — the
//    image's write calls against ours, and with a write failing at a random call (0, short or −1 returned);
//  - Diff_SaveGame_Maps: after LoadMapStand (the image's own loadMap): the image's real game object against ours from
//    our models (header, scenario, cells, objects, events) with random heroes on both sides.
// The 32 stack bytes of the header and the bytes after the save name's NUL are not compared (undefined).
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <random>
#include <set>
#include <string>
#include <vector>

#include "difftest/h3m_load_stand.h"
#include "difftest/read_sites.h"
#include "difftest/save_stand.h"
#include "h3/res/gzip.h"
#include "h3/res/gzip_writer.h"
#include "h3/res/inflate.h"
#include "h3/save/save_game.h"
#include "h3/save/save_read.h"
#include "test.h"

using namespace h3::save;
using savetest::Recording;

namespace {

bool All() {
    const char* e = std::getenv("H3_SAVE_ALL");
    return e && *e == '1';
}

std::vector<std::filesystem::path> SaveFiles(const std::string& game) {
    std::vector<std::filesystem::path> out;
    std::error_code ec;
    for (auto it = std::filesystem::recursive_directory_iterator(game + "/games", ec);
         !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
        if (!it->is_regular_file()) continue;
        std::string ext = it->path().extension().string();
        for (char& c : ext) c = char(std::toupper(uint8_t(c)));
        if (ext.size() == 4 && ext[0] == '.' && ((ext[1] == 'G' && ext[2] == 'M') || ext == ".CGM" || ext == ".TGM"))
            out.push_back(it->path());
    }
    std::sort(out.begin(), out.end());
    return test::Sample(out);  // every 8th save unless H3_FULL
}

std::vector<uint8_t> ReadFile(const std::filesystem::path& p) {
    std::ifstream f(p, std::ios::binary);
    return std::vector<uint8_t>(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}

// The empty vectors game::save hands to write, in its order, with their "has a buffer" flags (without a buffer each
// one is a NULL write).
struct EmptyVector {
    std::string name;
    bool* hasBuffer;
};
std::vector<EmptyVector> EmptyVectors(SaveGameState& s) {
    std::vector<EmptyVector> n;
    SaveExtras& x = s.extras;
    if (s.blackMarkets.empty()) n.push_back({"black markets", &x.blackMarketsBuffer});
    for (size_t i = 0; i < 8; ++i)
        if (s.monolithsTwoWay[i].empty()) n.push_back({"two-way monoliths " + std::to_string(i), &x.monolithsTwoWayBuffer[i]});
    for (size_t i = 0; i < 8; ++i)
        if (s.monolithsOneWay[i].empty()) n.push_back({"one-way monoliths " + std::to_string(i), &x.monolithsOneWayBuffer[i]});
    if (s.whirlpools.empty()) n.push_back({"whirlpools", &x.whirlpoolsBuffer});
    if (s.gates.positions.empty()) n.push_back({"gate positions", &x.gatePositionsBuffer});
    if (s.gates.exits.empty()) n.push_back({"gate exits", &x.gateExitsBuffer});
    if (s.universities.empty()) n.push_back({"universities", &x.universitiesBuffer});
    for (CreatureBank& b : s.creatureBanks)
        if (b.list.empty()) n.push_back({"creature bank list", &b.hasBuffer});
    return n;
}

}  // namespace

TEST(Diff_SaveGame_UserSaves) {
    const std::string game = test::OriginalDir();
    const std::vector<std::filesystem::path> files = SaveFiles(game);
    if (files.empty()) SKIP("no saved games");
    const bool all = All();
    int bad = 0, read = 0, gzChecked = 0, gzSame = 0;
    size_t bytes = 0, calls = 0, nullWrites = 0;
    std::map<std::string, int> resetAt;
    for (size_t fi = 0; fi < files.size(); ++fi) {
        const std::string name = files[fi].filename().string();
        const std::vector<uint8_t> file = ReadFile(files[fi]);
        h3::res::GzReader gz;
        gz.OpenMemory(file.data(), file.size());
        const std::vector<uint8_t>& data = gz.Data();
        SaveGameState s;
        size_t consumed = 0;
        std::string err;
        if (ReadSavedGame(data.data(), data.size(), SaveDialect::HdSodSp, s, &consumed, &err) != 0) {
            if (bad++ < 8) test::Fail(__FILE__, __LINE__, name + ": not read: " + err);
            continue;
        }
        if (consumed != data.size()) {
            if (bad++ < 8)
                test::Fail(__FILE__, __LINE__, name + ": read " + std::to_string(consumed) + " of " + std::to_string(data.size()));
            continue;
        }
        ++read;
        bytes += data.size();
        Recording r;
        savetest::OurFile f(r);
        const int result = SaveGameData(s, f);  // the file as read (SoD_SP's hook would redo its event)
        if (result != 0 || r.data != data) {
            size_t k = 0;
            while (k < r.data.size() && k < data.size() && r.data[k] == data[k]) ++k;
            if (bad++ < 8)
                test::Fail(__FILE__, __LINE__, name + ": written again: result " + std::to_string(result) + ", first difference at " +
                                                   std::to_string(k) + " (sizes " + std::to_string(r.data.size()) + "/" +
                                                   std::to_string(data.size()) + ")");
            continue;
        }
        calls += r.calls.size();
        // The trailer's CRC covers the data after the last NULL write.
        if (file.size() < 8) continue;
        uint32_t crc;
        std::memcpy(&crc, file.data() + file.size() - 8, 4);
        const std::vector<EmptyVector> names = EmptyVectors(s);
        std::vector<size_t> nulls;
        for (size_t i = 0; i < r.calls.size(); ++i)
            if (r.calls[i].null) nulls.push_back(i);
        nullWrites += nulls.size();
        if (nulls.size() != names.size()) {
            if (bad++ < 8) test::Fail(__FILE__, __LINE__, name + ": NULL writes " + std::to_string(nulls.size()) + "/" +
                                                              std::to_string(names.size()));
            continue;
        }
        int64_t last = -1;  // the last NULL write whose following data has the trailer's CRC
        for (size_t k = 0; k < nulls.size(); ++k) {
            const size_t at = r.calls[nulls[k]].offset;
            if (h3::res::Crc32(data.data() + at, data.size() - at) == crc) last = int64_t(k);
        }
        if (last < 0) {
            if (bad++ < 8) test::Fail(__FILE__, __LINE__, name + ": no NULL write matches the trailer's CRC");
            continue;
        }
        ++resetAt[names[size_t(last)].name];
        // The file itself, written by ours through GzSaveFile ("wb6+"): that empty vector without a buffer, the ones
        // after it with one (those before it do not matter: the CRC restarts there).
        if (!all && fi % 16 != 0) continue;
        ++gzChecked;
        for (size_t k = 0; k < names.size(); ++k) *names[k].hasBuffer = int64_t(k) != last;
        h3::res::GzWriter w;
        w.OpenMemory("wb6+");
        GzSaveFile gf(w);
        SaveGameData(s, gf);
        w.Close();
        if (w.Data() == file) {
            ++gzSame;
        } else if (bad++ < 8) {
            test::Fail(__FILE__, __LINE__, name + ": the compressed file differs");
        }
    }
    std::printf("  %zu saves: %d read and written again identically (%zu bytes, %zu write calls, %zu NULL writes); "
                "%d of %d compressed again byte for byte (H3_SAVE_ALL=1: all); the CRC reset (last NULL write):",
                files.size(), read, bytes, calls, nullWrites, gzSame, gzChecked);
    for (const auto& kv : resetAt) std::printf(" %s x%d;", kv.first.c_str(), kv.second);
    std::printf("\n");
    CHECK_EQ(bad, 0);
    CHECK_EQ(read, int(files.size()));
}

TEST(Diff_SaveGame_UserSavesImage) {
    const std::string game = test::OriginalDir();
    const std::vector<std::filesystem::path> files = SaveFiles(game);
    if (files.empty()) SKIP("no saved games");
    const bool all = All();
    int bad = 0, compared = 0;
    size_t calls = 0;
    for (size_t fi = 0; fi < files.size(); ++fi) {
        if (!all && fi % 20 != 0) continue;
        const std::string name = files[fi].filename().string();
        const std::vector<uint8_t> file = ReadFile(files[fi]);
        h3::res::GzReader gz;
        gz.OpenMemory(file.data(), file.size());
        SaveGameState s;
        if (ReadSavedGame(gz.Data().data(), gz.Data().size(), SaveDialect::HdSodSp, s, nullptr, nullptr) != 0) continue;
        s.sodSpCounts = false;  // the image is the plain game
        s.hdTail.clear();
        Recording ours, image;
        savetest::OurFile f(ours);
        h3::mod::SodSpNewLiveGame(h3::mod::SodSpSessionState());  // a new game, its own event list
        const int ro = SaveGame(s, f);
        savetest::ImageGame ig(s);
        ig.Use();
        const int ri = savetest::ImageSave(ig.Game(), image);
        ig.Restore();
        std::string d = savetest::CompareRecordings(image, ours);
        if (d.empty() && ri != ro) d = "result " + std::to_string(ri) + "/" + std::to_string(ro);
        if (!d.empty()) {
            if (bad++ < 8) test::Fail(__FILE__, __LINE__, name + ": " + d);
            continue;
        }
        ++compared;
        calls += ours.calls.size();
    }
    std::printf("  %d saves through the image's game::save: the same %zu write calls (H3_SAVE_ALL=1: all saves)\n",
                compared, calls);
    CHECK_EQ(bad, 0);
    CHECK(compared > 0);
}

namespace {

// ---- Random states ----

struct Rand {
    std::mt19937 g;
    explicit Rand(uint32_t seed) : g(seed) {}
    uint32_t U(uint32_t n) { return n ? uint32_t(g() % n) : 0; }
    bool P(int percent) { return int(g() % 100) < percent; }
    uint8_t B() { return uint8_t(g()); }
    void Fill(void* p, size_t n) {
        uint8_t* b = static_cast<uint8_t*>(p);
        for (size_t i = 0; i < n; ++i) b[i] = B();
    }
    // Mostly small values, sometimes the edges.
    int32_t Val() {
        switch (U(6)) {
        case 0: return -1;
        case 1: return int32_t(g());
        default: return int32_t(U(300));
        }
    }
    // A string: empty, short, long, sometimes with a NUL inside or high bytes.
    std::string Str(size_t maxLen = 300) {
        const uint32_t kind = U(10);
        if (kind == 0) return std::string();
        size_t n = kind < 7 ? U(40) + 1 : U(uint32_t(maxLen)) + 1;
        std::string s(n, 'a');
        for (char& c : s) c = char(P(10) ? B() : 'A' + U(26));
        if (P(15)) s[U(uint32_t(n))] = '\0';
        return s;
    }
};

h3::game::HeroState RandomHero(Rand& r) {
    uint8_t buf[h3::game::kHeroStateSize];
    r.Fill(buf, sizeof buf);
    h3::game::HeroState h;
    h3::game::HeroFromBytes(buf, h);
    h.biography = r.Str(200);
    return h;
}

h3::game::TownState RandomTown(Rand& r) {
    uint8_t buf[h3::game::kTownStateSize];
    r.Fill(buf, sizeof buf);
    h3::game::TownState t;
    h3::game::TownFromBytes(buf, t);
    t.name = r.Str(30);
    return t;
}

void RandomArmy(Rand& r, int32_t types[7], int32_t counts[7]) {
    for (int k = 0; k < 7; ++k) {
        types[k] = r.P(40) ? -1 : r.Val();
        counts[k] = r.Val();
    }
}

h3::map::Quest RandomQuest(Rand& r, int32_t type) {
    h3::map::Quest q;
    q.type = type;
    q.seerHut = r.B();
    q.proposal = r.Str(100);
    q.progress = r.Str(100);
    q.completion = r.Str(100);
    q.textVariant = r.Val();
    q.deadline = r.Val();
    q.value = uint32_t(r.Val());
    r.Fill(q.primary.data(), 4);
    for (uint32_t k = r.U(4); k; --k) q.artifacts.push_back(r.Val());
    for (uint32_t k = r.U(4); k; --k) {
        q.creatureTypes.push_back(r.Val());
        q.creatureCounts.push_back(r.Val());
    }
    if (r.P(10)) q.creatureCounts.push_back(r.Val());  // more counts than types: only the types' count is written
    r.Fill(q.resources.data(), 0x1c);
    return q;
}

// A random state game::save can write (no undefined behaviour of the original).
SaveGameState RandomState(Rand& r) {
    SaveGameState s;
    s.campaign = uint8_t(r.P(30) ? 1 + r.U(3) : 0);
    s.mapKind = int32_t(r.U(3));
    r.Fill(s.headerStack.data(), 0x20);
    // The map body first (the header's size follows it).
    const int32_t size = int32_t(1 + r.U(12));
    const uint8_t under = uint8_t(r.U(2));
    h3::map::InitMapBody(s.map.body, size, under);
    for (h3::map::MapCell& c : s.map.body.cells) {
        uint8_t raw[16];
        r.Fill(raw, sizeof raw);
        c.setup = uint32_t(r.Val());
        c.terrain = raw[0];
        c.terrainSprite = raw[1];
        c.river = raw[2];
        c.riverSprite = raw[3];
        c.road = raw[4];
        c.roadSprite = raw[5];
        c.flags = uint16_t(raw[6] | raw[7] << 8);
        for (uint32_t k = r.U(4); k; --k) c.draws.push_back({uint16_t(r.Val()), r.B(), r.B()});
        c.objectType = r.Val();
        c.objectSubtype = int16_t(r.Val());
        c.drawnObject = uint16_t(r.Val());
    }
    s.scenario.mapWidth = s.scenario.mapHeight = size;
    s.map.body.tileVision.resize(size_t(under + 1) * size_t(size) * size_t(size) * 2);
    r.Fill(s.map.body.tileVision.data(), s.map.body.tileVision.size());
    // The header.
    h3::map::MapHeader& h = s.mapInfo;
    r.Fill(h.raw.data(), h.raw.size());
    h.SetI32(0x18, r.P(80) ? size : int32_t(r.U(uint32_t(size) + 1)));
    h.SetU8(0x1c, under);
    static const uint8_t kVictory[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 0x80, 0xfe, 0xff, 0xff};
    static const uint8_t kLoss[] = {0, 1, 2, 3, 0x80, 0xff, 0xff};
    h.SetU8(0x30, kVictory[r.U(sizeof kVictory)]);
    h.SetU8(0x7c, kLoss[r.U(sizeof kLoss)]);
    h.SetU8(0x0c, uint8_t(r.P(50) ? 0 : r.B()));
    for (size_t i = 0; i < 8; ++i) {
        const size_t sl = h3::map::kSlotOffset + h3::map::kSlotSize * i;
        h.SetU8(sl + 0x0b, uint8_t(r.P(50) ? 0 : r.B()));
        h.SetI32(sl + 0x1c, r.P(40) ? -1 : r.Val());
        h.raw[sl + 0x24 + r.U(16)] = 0;  // a NUL within the hero name
        for (uint32_t k = r.U(3); k; --k) h.slotHeroes[i].push_back({r.Val(), r.Str(20)});
    }
    for (uint32_t k = r.U(4); k; --k) h.placeholders.push_back(r.Val());
    for (uint32_t k = r.U(6); k; --k) h.customHeroes[int32_t(r.U(160))] = {r.Val(), r.Str(20), r.B()};
    h.name = r.Str(500);
    h.description = r.Str(2000);
    r.Fill(s.setupOptions.data(), s.setupOptions.size());
    // The campaign.
    CampaignInfo& c = s.campaignInfo;
    c.cheater = r.B();
    c.avgScoreAbove350 = r.B();
    c.mapIndex = r.B();
    c.bigCampaignIndex = r.Val();
    c.i08 = r.Val();
    c.crossoverArrayIndex = r.B();
    c.i10 = r.Val();
    c.text = r.Str(60);
    r.Fill(c.b24.data(), 0x15);
    for (uint32_t k = r.U(3); k; --k) {
        CrossoverGroup gr;
        for (uint32_t n = r.U(3); n; --n) gr.heroes.push_back(RandomHero(r));
        for (uint32_t n = r.U(4); n; --n) gr.artifacts.push_back({r.Val(), r.Val()});
        c.crossover.push_back(gr);
    }
    for (uint32_t k = r.U(4); k; --k) c.scenarios.push_back({r.B(), r.Val(), r.Val(), r.B(), r.B()});
    for (uint32_t k = r.U(5); k; --k) c.i6c.push_back(r.Val());
    s.saveName = r.Str(0x15e);
    s.saveName = s.saveName.c_str();  // a C string
    if (s.saveName.size() > 0x15e) s.saveName.resize(0x15e);
    r.Fill(s.nameBuffer.data(), s.nameBuffer.size());
    s.f1f454 = int16_t(r.Val());
    s.f1f635 = int8_t(r.B());
    r.Fill(s.isDead.data(), 8);
    s.currentPlayer = r.Val();
    s.g69955c = r.B();
    r.Fill(s.scenario.artifactBanned.data(), 0x90);
    r.Fill(s.randomArtifacts.data(), 0x90);
    r.Fill(s.scenario.bannedSkills.data(), 0x1c);
    {
        const std::string rumor = r.Str(0x12c);
        s.rumour.text = rumor.c_str();
    }
    r.Fill(s.rumour.cannedUsed.data(), 0x100);
    for (uint32_t k = r.U(5); k; --k) s.scenario.rumors.push_back({r.Str(200), r.B()});
    for (uint32_t k = r.U(4); k; --k) {
        std::array<uint8_t, 0x1c> e;
        r.Fill(e.data(), e.size());
        s.blackMarkets.push_back(e);
    }
    s.extras.blackMarketsBuffer = r.P(50);
    // The objects.
    h3::map::MapObjects& o = s.map.objects;
    for (uint32_t k = r.U(5); k; --k) {
        h3::map::ObjectTemplate t;
        t.defName = r.Str(20);
        t.width = r.B();
        t.height = r.B();
        t.colors = uint64_t(r.g()) << 16 | r.g();
        t.passability = uint64_t(r.g()) << 16 | r.g();
        t.shadow = uint64_t(r.g()) << 16 | r.g();
        t.entrances = uint64_t(r.g()) << 16 | r.g();
        t.type = r.Val();
        t.subtype = r.Val();
        t.flat = r.B();
        o.templates.push_back(t);
    }
    for (uint32_t k = r.U(8); k; --k) o.objects.push_back({uint32_t(r.Val()), r.B(), r.B(), r.B(), uint16_t(r.Val()), r.B()});
    for (uint32_t k = r.U(4); k; --k) {
        h3::map::Treasure t;
        t.message = r.Str(100);
        t.hasGuards = uint8_t(r.P(50) ? 0 : r.B());
        RandomArmy(r, t.guards.types, t.guards.counts);
        o.treasures.push_back(t);
    }
    for (uint32_t k = r.U(4); k; --k) {
        h3::map::MonsterMessage m;
        m.message = r.Str(100);
        for (int32_t& v : m.resources) v = r.Val();
        m.artifact = r.Val();
        o.monsterMessages.push_back(m);
    }
    for (uint32_t k = r.U(4); k; --k) {
        h3::map::BlackBox b;
        b.treasure.message = r.Str(100);
        b.treasure.hasGuards = uint8_t(r.P(50) ? 0 : r.B());
        RandomArmy(r, b.treasure.guards.types, b.treasure.guards.counts);
        b.hasTreasure = uint8_t(r.P(50) ? 0 : r.B());
        b.experience = r.Val();
        b.mana = r.Val();
        b.morale = int8_t(r.B());
        b.luck = int8_t(r.B());
        for (int32_t& v : b.resources) v = r.Val();
        r.Fill(b.primary, 4);
        for (uint32_t n = r.U(4); n; --n) b.skills.push_back({r.Val(), r.Val()});
        for (uint32_t n = r.U(4); n; --n) b.artifacts.push_back(r.Val());
        for (uint32_t n = r.U(4); n; --n) b.spells.push_back(r.Val());
        RandomArmy(r, b.creatures.types, b.creatures.counts);
        o.blackBoxes.push_back(b);
    }
    for (uint32_t k = r.U(8); k; --k) {
        o.quests.push_back(RandomQuest(r, int32_t(1 + r.U(9))));
        QuestTail t;
        t.f44 = uint32_t(r.Val());
        t.f48 = uint16_t(r.Val());
        t.f4c = r.B();
        s.extras.questTails.push_back(t);
    }
    auto questRef = [&]() { return o.quests.empty() || r.P(25) ? -1 : int32_t(r.U(uint32_t(o.quests.size()))); };
    for (uint32_t k = r.U(5); k; --k) {
        h3::map::SeerHut hut;
        hut.quest = questRef();
        hut.visited = r.B();
        hut.rewardType = r.Val();
        hut.reward = r.Val();
        hut.reward2 = r.Val();
        hut.name = r.B();
        o.seerHuts.push_back(hut);
        s.extras.seerHutByte12.push_back(r.B());
    }
    for (uint32_t k = r.U(5); k; --k) o.questGuards.push_back({questRef(), r.B()});
    for (uint32_t k = r.U(4); k; --k) {
        h3::map::TimedEvent e;
        e.text = r.Str(200);
        for (int32_t& v : e.resources) v = r.Val();
        e.players = r.B();
        e.humans = r.B();
        e.computers = r.B();
        e.firstDay = uint16_t(r.Val());
        e.period = uint16_t(r.Val());
        s.map.events.push_back(e);
    }
    for (uint32_t k = r.U(4); k; --k) {
        h3::map::TownEvent e;
        e.event.text = r.Str(200);
        for (int32_t& v : e.event.resources) v = r.Val();
        e.event.players = r.B();
        e.event.humans = r.B();
        e.event.computers = r.B();
        e.event.firstDay = uint16_t(r.Val());
        e.event.period = uint16_t(r.Val());
        e.town = r.B();
        e.buildings = uint64_t(r.g()) << 32 | r.g();
        for (uint16_t& v : e.creatures) v = uint16_t(r.Val());
        o.townEvents.push_back(e);
    }
    for (uint32_t k = r.U(4); k; --k) o.signs.push_back({r.B(), r.Str(100)});
    for (uint32_t k = r.U(4); k; --k) {
        h3::map::Mine m;
        m.owner = r.B();
        m.type = r.B();
        m.abandoned = r.B();
        RandomArmy(r, m.guards.types, m.guards.counts);
        m.x = r.B();
        m.y = r.B();
        m.z = r.B();
        o.mines.push_back(m);
    }
    for (uint32_t k = r.U(4); k; --k) {
        h3::map::Dwelling d;
        d.type = r.B();
        d.subtype = r.B();
        for (int32_t& v : d.creatures) v = r.Val();
        for (int16_t& v : d.counts) v = int16_t(r.Val());
        RandomArmy(r, d.guards.types, d.guards.counts);
        d.x = r.B();
        d.y = r.B();
        d.z = r.B();
        d.owner = r.B();
        d.unknown58 = r.B();
        o.dwellings.push_back(d);
    }
    for (uint32_t k = r.U(4); k; --k) {
        h3::map::Garrison gr;
        gr.owner = r.B();
        RandomArmy(r, gr.army.types, gr.army.counts);
        gr.removable = r.B();
        gr.x = r.B();
        gr.y = r.B();
        gr.z = r.B();
        o.garrisons.push_back(gr);
    }
    for (uint32_t k = r.U(4); k; --k) {
        h3::map::Boat b;
        b.x = uint16_t(r.Val());
        b.y = uint16_t(r.Val());
        b.z = uint16_t(r.Val());
        b.obscuring = r.B();
        b.px = uint16_t(r.U(1024));
        b.py = uint16_t(r.U(1024));
        b.pz = uint8_t(r.U(16));
        b.cellObjectType = r.Val();
        b.cellEntrance = r.B();
        b.cellSetup = uint32_t(r.Val());
        b.active = r.B();
        b.index = r.B();
        b.subtype = r.B();
        b.unknown1b = r.B();
        b.owner = r.B();
        b.hero = r.Val();
        b.unknown24 = r.B();
        o.boats.push_back(b);
        s.extras.boatPositionBits.push_back(r.g() & ~(0x3ffu | 0x3ffu << 16 | 0xfu << 26));
    }
    s.obeliskCount = r.B();
    r.Fill(s.obeliskVisited.data(), 0x30);
    for (PlayerRecord& p : s.players) r.Fill(p.raw.data(), p.raw.size());
    for (uint32_t k = r.U(5); k; --k) s.towns.push_back(RandomTown(r));
    for (int i = 0; i < h3::game::kHeroCount; ++i) s.heroes.push_back(RandomHero(r));
    r.Fill(s.scenario.heroOwner.data(), 0x9c);
    for (int32_t& v : s.scenario.heroMayBeHiredBy) v = int32_t(r.g());
    s.f1f4d4 = r.B();
    s.f1f634 = r.B();
    s.grail = {int16_t(r.Val()), int16_t(r.Val()), r.B(), r.B(), r.B()};
    s.cheater = r.B();
    s.date = {uint16_t(r.Val()), uint16_t(r.Val()), uint16_t(r.Val())};
    r.Fill(s.f1f644.data(), 0x20);
    for (int32_t& v : s.artifactMerchant) v = r.Val();
    r.Fill(s.visited.data(), 0x20);
    r.Fill(s.keymasters.data(), 8);
    r.Fill(s.cartographers.data(), 6);
    r.Fill(s.f4e372.data(), 3);
    auto points = [&](std::vector<uint32_t>& v, bool& buffer) {
        for (uint32_t k = r.P(50) ? 0 : r.U(5); k; --k) v.push_back(uint32_t(r.g()));
        buffer = r.P(50);
    };
    for (size_t i = 0; i < 8; ++i) {
        bool b1 = false, b2 = false;
        points(s.monolithsTwoWay[i], b1);
        points(s.monolithsOneWay[i], b2);
        s.extras.monolithsTwoWayBuffer[i] = b1;
        s.extras.monolithsOneWayBuffer[i] = b2;
    }
    points(s.whirlpools, s.extras.whirlpoolsBuffer);
    points(s.gates.positions, s.extras.gatePositionsBuffer);
    {
        std::vector<uint32_t> exits;
        points(exits, s.extras.gateExitsBuffer);
        s.gates.exits.assign(exits.begin(), exits.end());
    }
    for (uint32_t k = r.U(4); k; --k) {
        std::array<uint8_t, 0x10> e;
        r.Fill(e.data(), e.size());
        s.universities.push_back(e);
    }
    s.extras.universitiesBuffer = r.P(50);
    for (uint32_t k = r.U(4); k; --k) {
        CreatureBank b;
        r.Fill(b.raw.data(), b.raw.size());
        for (uint32_t n = r.P(50) ? 0 : r.U(4); n; --n) b.list.push_back(r.Val());
        b.hasBuffer = r.P(50);
        s.creatureBanks.push_back(b);
    }
    for (uint32_t k = r.U(8); k; --k) {
        EventRecord e;
        e.type = uint8_t(1 + r.U(11));
        r.Fill(e.raw.data(), e.raw.size());
        e.hero = r.Val();
        e.boat = r.B();
        e.shroud.player = r.B();
        for (uint32_t n = r.U(4); n; --n)
            e.shroud.entries.push_back({uint16_t(r.g()), uint16_t(r.g()), uint16_t(r.g()), uint16_t(r.g())});
        s.records.push_back(e);
    }
    // Rare edges: a string whose length word is negative (the writers fail there), a big black market list.
    if (r.P(3)) s.scenario.rumors.push_back({std::string(0x8000 + r.U(0x100), 'x'), 0});
    if (r.P(3)) s.map.events.push_back({std::string(0x9000, 'y'), {}, 1, 1, 1, 1, 1});
    return s;
}

}  // namespace

TEST(Diff_SaveGame_Synthetic) {
    const int rounds = All() ? 3000 : 300;
    int bad = 0, compared = 0, failures = 0, failed = 0, swept = 0;
    size_t calls = 0;
    readsites::Seen sites;  // the image's write call sites (and caller chains) already failed once
    std::map<int, int> results;
    for (int round = 0; round < rounds; ++round) {
        Rand r(uint32_t(round * 7919 + 13));
        const SaveGameState s = RandomState(r);
        Recording ours;
        savetest::OurFile f(ours);
        h3::mod::SodSpNewLiveGame(h3::mod::SodSpSessionState());  // a new game, its own event list
        const int ro = SaveGame(s, f);
        if (ro == kNotReproduced) {
            if (bad++ < 8) test::Fail(__FILE__, __LINE__, "round " + std::to_string(round) + ": not reproduced");
            continue;
        }
        savetest::ImageGame ig(s);
        ig.Use();
        Recording image;
        const int ri = savetest::ImageSave(ig.Game(), image);
        std::string d = savetest::CompareRecordings(image, ours);
        if (d.empty() && ri != ro) d = "result " + std::to_string(ri) + "/" + std::to_string(ro);
        if (!d.empty()) {
            ig.Restore();
            if (bad++ < 8) test::Fail(__FILE__, __LINE__, "round " + std::to_string(round) + ": " + d);
            continue;
        }
        ++compared;
        ++results[ro];
        calls += ours.calls.size();
        // A write that fails at a random call: 0, one byte short, −1 (passes the unsigned checks) or one more; in the
        // first state saved whole (and every 100th round with H3_SAVE_ALL=1) every write of 5 bytes or more returns half
        // its length, in turn (the thresholds of the checks: some compare with less than the length).
        std::vector<std::pair<int64_t, int32_t>> inject;
        for (int k = 0; k < 4 && !ours.calls.empty(); ++k) {
            const int64_t at = int64_t(r.U(uint32_t(ours.calls.size())));
            const int32_t len = ours.calls[size_t(at)].len;
            const int32_t choices[4] = {0, len > 0 ? len - 1 : 0, -1, len + 1};
            inject.push_back({at, choices[r.U(4)]});
        }
        if (ro == 0 && (swept == 0 || (All() && round % 100 == 0))) {
            ++swept;
            for (size_t i = 0; i < ours.calls.size(); ++i)
                if (ours.calls[i].len >= 5) inject.push_back({int64_t(i), ours.calls[i].len / 2});
        }
        // Every image call site met for the first time (read_sites.h: the write's site and its callers): that write
        // one byte short (0 for an empty one) and -1, so each writer's checks after a failed write run.
        for (size_t i = 0; i < image.calls.size(); ++i) {
            if (!sites.insert({image.calls[i].site, image.calls[i].callers}).second) continue;
            const int32_t len = image.calls[i].len;
            inject.push_back({int64_t(i), len > 0 ? len - 1 : 0});
            inject.push_back({int64_t(i), -1});
        }
        for (const auto& in : inject) {
            Recording o2, i2;
            o2.failAt = i2.failAt = in.first;
            o2.failResult = i2.failResult = in.second;
            savetest::OurFile f2(o2);
            const int ro2 = SaveGame(s, f2);
            const int ri2 = savetest::ImageSave(ig.Game(), i2);
            std::string d2 = savetest::CompareRecordings(i2, o2);
            if (d2.empty() && ri2 != ro2) d2 = "result " + std::to_string(ri2) + "/" + std::to_string(ro2);
            if (!d2.empty() && bad++ < 8)
                test::Fail(__FILE__, __LINE__, "round " + std::to_string(round) + " failing call " +
                                                   std::to_string(o2.failAt) + " -> " + std::to_string(o2.failResult) + ": " + d2);
            ++failures;
            failed += ro2 != 0;
        }
        ig.Restore();
    }
    std::printf("  %d of %d random states written alike (%zu write calls; results:", compared, rounds, calls);
    for (const auto& kv : results) std::printf(" %d x%d", kv.first, kv.second);
    std::printf("); %d runs with a failing write (%d of them returned -1), %zu image write sites\n", failures,
                failed, sites.size());
    CHECK_EQ(bad, 0);
}

// GF-IO-12: game::saveString GOG 0x4bbb60 with strings past 0x7fff bytes, in a sign's message. The length is written
// as a word; a word of 0 or below (0x8000..0xffff, 0x10000) writes nothing more and returns it (a negative word fails
// the save); a positive word copies the C string into a zeroed word + 1 buffer: equal while the C string (up to an
// embedded NUL) fits, a heap overrun past it (ours refuses; the image is not run).
TEST(Diff_SaveGame_LongStrings) {
    struct Case {
        uint32_t size, nul;  // the string's size and where its first NUL is (size: none)
        bool overrun;
    };
    const Case cases[] = {{0x7FFF, 0x7FFF, false},   {0x8000, 0x8000, false},  {0x8001, 0x8001, false},
                          {0xFFFF, 0xFFFF, false},   {0x10000, 0x10000, false}, {0x10001, 0, false},
                          {0x10005, 3, false},       {0x10005, 5, false},       {0x17FFF, 0x10, false},
                          {0x18000, 0x18000, false}, {0x10001, 0x10001, true},  {0x10005, 6, true}};
    int bad = 0, compared = 0, refused = 0, round = 0;
    for (const Case& c : cases) {
        Rand r(uint32_t(0x5157 + 31 * round++));
        SaveGameState s = RandomState(r);
        std::string text(c.size, 'q');
        if (c.nul < c.size) text[c.nul] = '\0';
        std::vector<h3::map::Sign>& signs = s.map.objects.signs;
        if (signs.empty()) signs.push_back({1, std::string()});
        signs[0].message = text;
        Recording ours;
        savetest::OurFile f(ours);
        h3::mod::SodSpNewLiveGame(h3::mod::SodSpSessionState());  // a new game, its own event list
        const int ro = SaveGame(s, f);
        if (c.overrun) {
            if (ro == kNotReproduced) ++refused;
            else if (bad++ < 8)
                test::Fail(__FILE__, __LINE__, "size " + std::to_string(c.size) + ": an overrun not refused");
            continue;
        }
        savetest::ImageGame ig(s);
        ig.Use();
        Recording image;
        const int ri = savetest::ImageSave(ig.Game(), image);
        ig.Restore();
        std::string d = savetest::CompareRecordings(image, ours);
        if (d.empty() && ri != ro) d = "result " + std::to_string(ri) + "/" + std::to_string(ro);
        if (!d.empty() && bad++ < 8)
            test::Fail(__FILE__, __LINE__, "size " + std::to_string(c.size) + ", NUL at " + std::to_string(c.nul) + ": " + d);
        ++compared;
    }
    std::printf("  long sign messages: %d written alike, %d heap overruns refused\n", compared, refused);
    CHECK_EQ(bad, 0);
    CHECK_EQ(compared, 10);
    CHECK_EQ(refused, 2);
}

// GF-IO-19: saveVector with more than 0x7fff elements (a hacked map's whirlpools, universities, a creature bank's
// artifacts): the count's word is negative from 0x8000 on and the original passes (short)count * size as a negative
// length to gzwrite, reading past the vector (an access violation): ours refuses (the image is not run). 0x7fff,
// 0x10000 (the word 0: nothing written) and 0x10001 (the word 1: one element) are written alike.
TEST(Diff_SaveGame_HugeVectors) {
    const uint32_t counts[] = {0x7fff, 0x8000, 0xffff, 0x10000, 0x10001};
    int bad = 0, compared = 0, refused = 0, round = 0;
    for (int kind = 0; kind < 3; ++kind)
        for (const uint32_t n : counts) {
            Rand r(uint32_t(0x4d2ae0 + 17 * round++));
            SaveGameState s = RandomState(r);
            if (kind == 0) {
                s.whirlpools.assign(n, 0);
                for (uint32_t k = 0; k < n; ++k) s.whirlpools[k] = k * 0x10001u;
                s.extras.whirlpoolsBuffer = true;
            } else if (kind == 1) {
                s.universities.assign(n, {});
                for (uint32_t k = 0; k < n; ++k) s.universities[k][k % 16] = uint8_t(k);
                s.extras.universitiesBuffer = true;
            } else {
                if (s.creatureBanks.empty()) continue;
                s.creatureBanks[0].list.assign(n, 7);
                s.creatureBanks[0].hasBuffer = true;
            }
            const bool negative = (n & 0x8000) != 0;
            Recording ours;
            savetest::OurFile f(ours);
            h3::mod::SodSpNewLiveGame(h3::mod::SodSpSessionState());  // a new game, its own event list
            const int ro = SaveGame(s, f);
            const std::string what = "kind " + std::to_string(kind) + ", " + std::to_string(n) + " elements";
            if (negative) {
                if (ro == -1) continue;  // the random state's save failed before the vector (the image's would too)
                if (ro == kNotReproduced) ++refused;
                else if (bad++ < 8) test::Fail(__FILE__, __LINE__, what + ": not refused");
                continue;
            }
            savetest::ImageGame ig(s);
            ig.Use();
            Recording image;
            const int ri = savetest::ImageSave(ig.Game(), image);
            ig.Restore();
            std::string d = savetest::CompareRecordings(image, ours);
            if (d.empty() && ri != ro) d = "result " + std::to_string(ri) + "/" + std::to_string(ro);
            if (!d.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, what + ": " + d);
            ++compared;
        }
    std::printf("  huge vectors: %d written alike, %d refused (a negative word)\n", compared, refused);
    CHECK_EQ(bad, 0);
    CHECK(compared >= 6);
    CHECK(refused >= 4);
}

// A write failing at every write site of the image's game::save (read_sites.h): the image's calls of a whole save are
// recorded with their call sites and callers, then the save is run again on both sides with the first call of each
// site (per caller chain) returning 0 and then -1 (which passes the unsigned checks), so every writer's failure exit
// and its callers' checks run. The calls, bytes and results must agree. The states: the smallest user saves and
// random ones (every quest and record type).
TEST(Diff_SaveGame_FailAtWrites) {
    const std::string game = test::OriginalDir();
    std::vector<std::filesystem::path> files = SaveFiles(game);
    {
        std::error_code ec;
        std::stable_sort(files.begin(), files.end(), [&](const auto& a, const auto& b) {
            return std::filesystem::file_size(a, ec) < std::filesystem::file_size(b, ec);
        });
        files.resize(std::min(files.size(), size_t(test::Full() ? 8 : 1)));
    }
    std::vector<SaveGameState> states;
    for (const auto& path : files) {
        const std::vector<uint8_t> file = ReadFile(path);
        h3::res::GzReader gz;
        gz.OpenMemory(file.data(), file.size());
        SaveGameState s;
        if (ReadSavedGame(gz.Data().data(), gz.Data().size(), SaveDialect::HdSodSp, s, nullptr, nullptr) != 0) continue;
        s.sodSpCounts = false;
        s.hdTail.clear();
        states.push_back(std::move(s));
    }
    for (int round = 0; round < (test::Full() ? 60 : 10); ++round) {
        Rand r(uint32_t(round * 104729 + 7));
        states.push_back(RandomState(r));
    }
    int bad = 0, runs = 0, failed = 0;
    readsites::Seen seen;
    for (size_t si = 0; si < states.size(); ++si) {
        const SaveGameState& s = states[si];
        Recording ours, image;
        savetest::OurFile f(ours);
        h3::mod::SodSpNewLiveGame(h3::mod::SodSpSessionState());  // a new game, its own event list
        const int ro = SaveGame(s, f);
        if (ro == kNotReproduced) continue;
        savetest::ImageGame ig(s);
        ig.Use();
        const int ri = savetest::ImageSave(ig.Game(), image);
        std::string d = savetest::CompareRecordings(image, ours);
        if (d.empty() && ri != ro) d = "result " + std::to_string(ri) + "/" + std::to_string(ro);
        if (!d.empty()) {
            ig.Restore();
            if (bad++ < 8) test::Fail(__FILE__, __LINE__, "state " + std::to_string(si) + ": " + d);
            continue;
        }
        for (size_t i = 0; i < image.calls.size(); ++i) {
            const savetest::Call& c = image.calls[i];
            if (!seen.insert({c.site, c.callers}).second) continue;
            for (int32_t result : {0, -1}) {
                Recording o2, i2;
                o2.failAt = i2.failAt = int64_t(i);
                o2.failResult = i2.failResult = result;
                savetest::OurFile f2(o2);
                const int ro2 = SaveGame(s, f2);
                const int ri2 = savetest::ImageSave(ig.Game(), i2);
                std::string d2 = savetest::CompareRecordings(i2, o2);
                if (d2.empty() && ri2 != ro2) d2 = "result " + std::to_string(ri2) + "/" + std::to_string(ro2);
                if (!d2.empty() && bad++ < 8)
                    test::Fail(__FILE__, __LINE__, "state " + std::to_string(si) + " failing call " + std::to_string(i) +
                                                       " -> " + std::to_string(result) + ": " + d2);
                ++runs;
                failed += ro2 != 0;
            }
        }
        ig.Restore();
    }
    std::printf("  %zu states, %zu write sites, %d runs with a failing write (%d returned -1)\n", states.size(),
                seen.size(), runs, failed);
    CHECK_EQ(bad, 0);
    CHECK(runs > 0);
}


TEST(Diff_SaveGame_Maps) {
    const std::string game = test::OriginalDir();
    const std::vector<std::filesystem::path> maps = h3mtest::MapFiles(game);
    if (maps.empty()) SKIP("no maps");
    h3mtest::MapStand st(game);
    h3mtest::LoadMapStand ls(st);
    CHECK(ls.Ready());
    const bool all = All();
    int bad = 0, compared = 0, notLoaded = 0;
    size_t calls = 0, bytes = 0, quests = 0;
    for (size_t mi = 0; mi < maps.size(); ++mi) {
        if (!all && mi % 3 != 0) continue;
        h3::res::GzReader gz;
        if (!gz.Open(maps[mi].string())) continue;
        const std::string name = maps[mi].filename().string();
        std::string loadDiff;
        if (ls.Load(gz.Data(), mi, uint32_t(mi * 5113 + 7), &loadDiff) != h3mtest::LoadMapStand::Result::Same) {
            ++notLoaded;
            continue;
        }
        uint8_t* g = ls.g;
        h3mtest::MapStand::Use(g);
        // Everything game::save reads from the image's object, then ours over it: the header, the scenario state, the
        // map body and objects, the events (what loadMap left on both sides).
        SaveGameState img;
        savetest::ReadImageGame(g, img);
        SaveGameState s = img;
        s.mapInfo = ls.ours.header;
        s.scenario = ls.ours.scenario;
        s.map = ls.ours.map;
        // The quest fields the model does not keep and the seer huts' +0x12: from the image's huts and guards.
        const h3::map::MapObjects& o = s.map.objects;
        s.extras.questTails.clear();
        for (const h3::map::Quest& q : o.quests) s.extras.questTails.push_back(DefaultQuestTail(q.type));
        auto tail = [&](int32_t ours, int32_t theirs) {
            if (ours >= 0 && theirs >= 0 && size_t(ours) < o.quests.size() && size_t(theirs) < img.extras.questTails.size())
                s.extras.questTails[size_t(ours)] = img.extras.questTails[size_t(theirs)];
        };
        for (size_t i = 0; i < o.seerHuts.size() && i < img.map.objects.seerHuts.size(); ++i)
            tail(o.seerHuts[i].quest, img.map.objects.seerHuts[i].quest);
        // The reward bytes readObject leaves as stack garbage (h3m_quests.h: the hut is built on its stack) from the
        // image: by reward type, the bytes of +0x09 and +0x0D the reader writes.
        for (size_t i = 0; i < o.seerHuts.size() && i < img.map.objects.seerHuts.size(); ++i) {
            h3::map::SeerHut& h = s.map.objects.seerHuts[i];
            const h3::map::SeerHut& t = img.map.objects.seerHuts[i];
            const int32_t type = h.rewardType;
            const uint32_t m1 = type == 3 || type == 4 ? 0xffu : (type >= 1 && type <= 10 ? 0xffffffffu : 0);
            const uint32_t m2 = type == 5 || type == 7 ? 0xffffffffu : type == 6 ? 0xffu : type == 10 ? 0xffffu : 0;
            h.reward = int32_t((uint32_t(h.reward) & m1) | (uint32_t(t.reward) & ~m1));
            h.reward2 = int32_t((uint32_t(h.reward2) & m2) | (uint32_t(t.reward2) & ~m2));
        }
        for (size_t i = 0; i < o.questGuards.size() && i < img.map.objects.questGuards.size(); ++i)
            tail(o.questGuards[i].quest, img.map.objects.questGuards[i].quest);
        quests += o.quests.size();
        // Random heroes on both sides (the image's records are put back afterwards).
        Rand r(uint32_t(mi * 31 + 5));
        std::vector<uint8_t> savedHeroes(g + h3::game::kGameHeroes,
                                         g + h3::game::kGameHeroes + h3::game::kHeroCount * h3::game::kHeroStateSize);
        savetest::Arena arena;
        for (int i = 0; i < h3::game::kHeroCount; ++i) {
            s.heroes[size_t(i)] = RandomHero(r);
            uint8_t* e = g + h3::game::kGameHeroes + size_t(i) * h3::game::kHeroStateSize;
            h3::game::HeroToBytes(s.heroes[size_t(i)], e);
            savetest::PutVcString(arena, e + h3::game::kHeroBiographyOffset, s.heroes[size_t(i)].biography);
        }
        Recording image, ours;
        const int ri = savetest::ImageSave(g, image);
        std::memcpy(g + h3::game::kGameHeroes, savedHeroes.data(), savedHeroes.size());
        savetest::OurFile f(ours);
        h3::mod::SodSpNewLiveGame(h3::mod::SodSpSessionState());  // a new game, its own event list
        const int ro = SaveGame(s, f);
        std::string d = savetest::CompareRecordings(image, ours);
        if (d.empty() && ri != ro) d = "result " + std::to_string(ri) + "/" + std::to_string(ro);
        if (!d.empty()) {
            if (bad++ < 8) test::Fail(__FILE__, __LINE__, name + ": " + d);
            continue;
        }
        ++compared;
        calls += ours.calls.size();
        bytes += ours.data.size();
    }
    std::printf("  %d maps saved alike after loadMap (%d not loaded alike; every 3rd map, H3_SAVE_ALL=1: all): %zu write "
                "calls, %zu bytes, %zu quests\n",
                compared, notLoaded, calls, bytes, quests);
    CHECK_EQ(bad, 0);
    CHECK(compared > 0);
}

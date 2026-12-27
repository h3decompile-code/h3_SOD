// The quest log with quests (doQuestLog GOG 0x52e430, TQuestLogWindow, the seer huts' and quest guards' log lines):
// random seer huts and quest guards with quests of the kinds the log names (experience, primary skills, a hero to
// defeat, artifacts, creatures, resources, being a hero, belonging to a player), their text variants and deadlines,
// the players that met them, on both sides; the image's quests are built by its createQuest 0x573240 and filled as
// type_quest's fields (h3/map/h3m_quests.h). Then the window: the slider dragged and clicked, keys, the exit.
// The monster quests (4) with the creature type setDefaultText left (real, -1 when the map's monster was not found, a
// save's hacked value), on a stream of their own.
#include <windows.h>

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <random>
#include <string>
#include <vector>

#include "difftest/coverage.h"
#include "difftest/quest_stand.h"
#include "difftest/screen_stand.h"
#include "h3/game/texts.h"
#include "h3/map/quest_texts.h"
#include "h3/ui/advmap/adv_hover.h"
#include "h3/ui/screens/quest_log.h"
#include "test.h"

using namespace h3::ui;
using namespace h3::ui::screens;

namespace {
namespace ql {  // GOG addresses
constexpr uistand::GogAddr kDoQuestLog = 0x52e430;
using queststand::kGuards;
using queststand::kHuts;
}  // namespace ql

using queststand::Between;
using queststand::ImageQuest;
using queststand::Put32;
using queststand::RandomQuest;

int ReportFault(const EXCEPTION_POINTERS* e) {
    std::fprintf(stderr, "  [image fault 0x%08lx at 0x%p]\n", e->ExceptionRecord->ExceptionCode,
                 e->ExceptionRecord->ExceptionAddress);
    return EXCEPTION_EXECUTE_HANDLER;
}

template <class F>
bool Guarded(F f) {
    __try {
        f();
        return true;
    } __except (ReportFault(GetExceptionInformation())) {
        return false;
    }
}

// A monster quest (4): the log line is getRequirementText's getArmyName(monster, 2). Its creature type as
// setDefaultText leaves it: a real creature, -1 (the map's monster identifier not found: setDefaultText returns before
// it sets the type), or a save's hacked short past 150 (getArmyName's empty name). Drawn from its own stream (uitest6).
h3::map::Quest MonsterQuest(std::mt19937& rq, bool seerHut) {
    h3::map::Quest q;
    q.type = 4;
    q.seerHut = uint8_t(seerHut);
    q.textVariant = Between(rq, 0, 2);
    q.deadline = rq() % 3 == 0 ? Between(rq, 1, 200) : -1;
    q.value = rq();
    const int kind = int(rq() % 6);
    // A real creature is 0..149: type 150 reads akCreatureTypeTraits' record 150 (the table's own pointer at 0x6747b0
    // and the data after it): the image's quest text faults on its name (0x56ea84, seen under H3_FULL, uitest7).
    q.monster = kind == 0 ? -1 : kind == 1 ? Between(rq, 151, 32767) : kind == 2 ? -Between(rq, 2, 32768) : Between(rq, 0, 149);
    q.target = q.monster == -1 ? 0xffffffffu : uint32_t(Between(rq, 0, 143) | Between(rq, 0, 143) << 16);
    q.killer = rq() % 4 == 0 ? Between(rq, 0, 7) : -1;
    return q;
}

}  // namespace

TEST(Diff_MapQuestLogQuests) {
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    // The stand records doQuestLog for the other screens: its first bytes back from the exe for this test.
    const uint8_t* original = s.port.exe.At(ql::kDoQuestLog, 5);
    if (!original) {
        test::Fail(__FILE__, __LINE__, "doQuestLog's bytes");
        return;
    }
    uistand::BytePatch restore(ql::kDoQuestLog, std::vector<uint8_t>(original, original + 5));
    // Our quest texts from our loaders (as newmap_stand's).
    const h3::game::GameTexts& t = s.port.db.texts;
    h3::map::QuestTexts texts;
    texts.seerHut = &t.seerHut;
    if (const h3::res::TextFileResource* gen = t.File(h3::game::TextFileId::General).res)
        for (size_t i = 0; i < gen->text.Count(); ++i) texts.general.push_back(gen->text.Line(i));
    for (int k = 0; k < 4; ++k) texts.primarySkills[size_t(k)] = t.File(h3::game::TextFileId::PrimaryStatNames).lines[size_t(k)];
    for (int k = 0; k < 7; ++k) texts.resources[size_t(k)] = t.File(h3::game::TextFileId::ResourceNames).lines[size_t(k)];
    for (int k = 0; k < 8; ++k) texts.playerColors[size_t(k)] = t.File(h3::game::TextFileId::PlayerColors).lines[size_t(k)];
    {
        const std::vector<const char*>& arr = t.File(h3::game::TextFileId::ArrayText).lines;
        size_t at = 0;
        for (int b = 0; b < 11; ++b) at += size_t(h3::game::kArrayTextBlocks[b].count);
        for (int k = 0; k < 9; ++k) texts.directions[size_t(k)] = arr[at + size_t(k)];
    }
    h3::map::QuestTextContext ctx;
    ctx.texts = &texts;
    ctx.heroes = &s.game.heroes;
    ctx.artifacts = &s.port.db.artifacts;
    ctx.creatures = &s.port.db.creatures;
    QuestLogWorld log;
    log.quests = &ctx;
    log.seerNames = &t.seerHut.names;
    if (t.seerHut.names.empty()) {
        test::Fail(__FILE__, __LINE__, "no seer names");
        return;
    }
    // The image's seer names (TSeerHut::getName: [0x69fab8] is a vector<std::string>, the names VC6 strings of 16
    // bytes - allocator, pointer, length, capacity): ours, put back by the stand's Disarm.
    std::vector<uint8_t> nameStrings(16 * t.seerHut.names.size(), 0), nameVector(16, 0);
    for (size_t k = 0; k < t.seerHut.names.size(); ++k) {
        uint8_t* e = nameStrings.data() + 16 * k;
        Put32(e + 4, uint32_t(uintptr_t(t.seerHut.names[k].c_str())));
        Put32(e + 8, uint32_t(t.seerHut.names[k].size()));
        Put32(e + 12, uint32_t(t.seerHut.names[k].size()));
    }
    Put32(nameVector.data() + 4, uint32_t(uintptr_t(nameStrings.data())));
    Put32(nameVector.data() + 8, uint32_t(uintptr_t(nameStrings.data() + nameStrings.size())));
    Put32(nameVector.data() + 12, uint32_t(uintptr_t(nameStrings.data() + nameStrings.size())));
    s.st.SetGlobal(uistand::GogAddr(0x69fab8), uint32_t(uintptr_t(nameVector.data())));
    // The out-of-range recheck (re/notes/oor-recheck-advmap.md): an edited seerhut.txt whose log formats (m_text4 of
    // every quest type, variant and column set) are empty, on both sides for one case in six (its own stream): the
    // listed quests' log lines are empty (TQuestLogWindow::updateQuestLocator's arms of an empty line). Ours from a
    // copy of the texts; the image's VC6 strings (g_seerHutTextB 0x69f0e8 / g_seerHutTextA 0x69e728) cleared and put
    // back after the case.
    h3::game::SeerHutTexts editedSeer = t.seerHut;
    for (h3::game::SeerHutColumn* col : {&editedSeer.seer[0], &editedSeer.seer[1], &editedSeer.seer[2],
                                         &editedSeer.guard[0], &editedSeer.guard[1], &editedSeer.guard[2]})
        for (size_t type = 1; type <= 9; ++type) (*col)[5 * type + 4].clear();
    int editedCases = 0;
    std::mt19937 r(8181);
    int bad = 0, cases = 0, refused = 0, lines = 0, faults = 0;
    std::map<int, int> refusedAt;
    const int n = test::Cases(640);
    for (int c = 0; c < n && bad < 8; ++c) {
        h3::map::NewMapGame& g = s.game;
        g.players = {};
        const int local = int(r() % 8);
        s.world.playerIsLocal = {};
        s.world.playerIsLocal[size_t(local)] = 1;
        g.players[size_t(local)].human = 1;
        for (size_t i = 0; i < g.heroes.size(); ++i) {
            g.heroes[i] = h3::game::HeroState();
            g.heroes[i].id = int(i);
            std::snprintf(g.heroes[i].name, sizeof g.heroes[i].name, "Hero %d", int(i) * 7 % 1000);
        }
        // The huts and the guards: met by the local player or not (a quest the log shows needs both).
        h3::map::MapObjects& o = g.map.map.objects;
        o.quests.clear();
        o.seerHuts.clear();
        o.questGuards.clear();
        const int huts = r() % 6 == 0 ? 0 : Between(r, 1, r() % 3 == 0 ? 24 : 8);
        const int guards = r() % 4 == 0 ? 0 : Between(r, 1, r() % 3 == 0 ? 20 : 6);
        auto met = [&] { return uint8_t(r() % 4 == 0 ? r() : r() % 3 == 0 ? 0 : 1u << local); };
        std::mt19937 rq(uint32_t(c) * 6151u + 77u);  // the monster quests' stream (uitest6)
        // uitest9: a save's seer hut flag flipped on a sixteenth of the quests (type_quest::load reads it): the hut's
        // log line from the guard's text column and the guard's from the hut's.
        std::mt19937 rf(uint32_t(c) * 3923u + 7u);
        for (int k = 0; k < huts; ++k) {
            h3::map::SeerHut h;
            if (r() % 10 != 0) {
                h.quest = int32_t(o.quests.size());
                o.quests.push_back(RandomQuest(r, true, s));
                if (rq() % 6 == 0) o.quests.back() = MonsterQuest(rq, true);
                if (rf() % 16 == 0) o.quests.back().seerHut ^= 1;
            }
            h.visited = met();
            h.name = uint8_t(r() % t.seerHut.names.size());
            o.seerHuts.push_back(h);
        }
        for (int k = 0; k < guards; ++k) {
            h3::map::QuestGuard q;
            if (r() % 10 != 0) {
                q.quest = int32_t(o.quests.size());
                o.quests.push_back(RandomQuest(r, false, s));
                if (rq() % 6 == 0) o.quests.back() = MonsterQuest(rq, false);
                if (rf() % 16 == 0) o.quests.back().seerHut ^= 1;
            }
            q.visited = met();
            o.questGuards.push_back(q);
        }
        // uitest9: a be-hero quest's hero without a name on a third of them (a hacked map's custom name).
        for (const h3::map::Quest& q : o.quests)
            if (q.type == 8 && q.value < g.heroes.size() && rf() % 3 == 0) g.heroes[q.value].name[0] = 0;
        s.SetPlayers(local, local, local);
        s.SyncGame();
        s.Reset(uint32_t(r()));
        // The image's huts and guards over records of ours (the quests the image's own).
        std::vector<uint8_t*> imageQuests;
        std::vector<uint8_t> hutRecords(size_t(huts) * 0x13 + 1, 0), guardRecords(size_t(guards) * 5 + 1, 0);
        bool built = true;
        for (const h3::map::Quest& q : o.quests) {
            imageQuests.push_back(ImageQuest(q));
            built = built && imageQuests.back();
        }
        for (int k = 0; k < huts; ++k) {
            const h3::map::SeerHut& h = o.seerHuts[size_t(k)];
            uint8_t* rec = hutRecords.data() + 0x13 * size_t(k);
            Put32(rec, h.quest < 0 ? 0u : uint32_t(uintptr_t(imageQuests[size_t(h.quest)])));
            rec[4] = h.visited;
            rec[0x11] = h.name;
        }
        for (int k = 0; k < guards; ++k) {
            const h3::map::QuestGuard& q = o.questGuards[size_t(k)];
            uint8_t* rec = guardRecords.data() + 5 * size_t(k);
            Put32(rec, q.quest < 0 ? 0u : uint32_t(uintptr_t(imageQuests[size_t(q.quest)])));
            rec[4] = q.visited;
        }
        struct EditedLogFormats {
            std::vector<std::pair<uint8_t*, std::array<uint8_t, 16>>> saved;
            ~EditedLogFormats() {
                for (const auto& [at, bytes] : saved) std::memcpy(at, bytes.data(), 16);
            }
        } editedLog;
        const bool edited = std::mt19937(uint32_t(c) * 2246822519u + 0x52e33au)() % 6 == 0;
        texts.seerHut = edited ? &editedSeer : &t.seerHut;
        if (edited) {
            ++editedCases;
            for (uint32_t base : {0x69f0e8u, 0x69e728u})
                for (uint32_t v = 0; v < 3; ++v)
                    for (uint32_t type = 1; type <= 9; ++type) {
                        uint8_t* str = reinterpret_cast<uint8_t*>(uintptr_t(uistand::ImageAddress(base) + 0x340 * v + 0x50 * type + 0x40));
                        std::array<uint8_t, 16> bytes;
                        std::memcpy(bytes.data(), str, 16);
                        editedLog.saved.push_back({str, bytes});
                        std::memset(str + 4, 0, 12);
                    }
        }
        uint8_t* game = s.refGame;
        uint8_t saved[32];
        std::memcpy(saved, game + ql::kHuts, 32);
        Put32(game + ql::kHuts + 4, uint32_t(uintptr_t(hutRecords.data())));
        Put32(game + ql::kHuts + 8, uint32_t(uintptr_t(hutRecords.data() + 0x13 * size_t(huts))));
        Put32(game + ql::kHuts + 12, uint32_t(uintptr_t(hutRecords.data() + 0x13 * size_t(huts))));
        Put32(game + ql::kGuards + 4, uint32_t(uintptr_t(guardRecords.data())));
        Put32(game + ql::kGuards + 8, uint32_t(uintptr_t(guardRecords.data() + 5 * size_t(guards))));
        Put32(game + ql::kGuards + 12, uint32_t(uintptr_t(guardRecords.data() + 5 * size_t(guards))));
        // An empty list is a VC6 vector without storage (NULL begin), as the game holds it.
        if (!huts) std::memset(game + ql::kHuts + 4, 0, 12);
        if (!guards) std::memset(game + ql::kGuards + 4, 0, 12);
        // The input: the slider (its arrows, its track, drags), the lines, the exit button, the keys; Enter at last.
        const int x0 = 205, y0 = 32;
        Message lost;
        lost.id = kMsgMouseMove;
        s.Post(lost);
        struct Rect {
            int x, y, w, h;
        };
        static const Rect kTargets[] = {{335, 112, 16, 16}, {335, 439, 16, 16}, {335, 128, 16, 311}, {324, 470, 32, 32},
                                        {45, 122, 285, 320}, {0, 0, 389, 535}};
        for (int i = Between(r, 0, 16); i > 0; --i) {
            if (r() % 8 == 0) {
                static const int kKeys[] = {0x49, 0x51, 0x47, 0x4f, 0x48, 0x50};
                Message k;
                k.id = kMsgKeyDown;
                k.codeX = kKeys[r() % std::size(kKeys)];
                s.Post(k);
                k.id = kMsgKeyUp;
                s.Post(k);
                continue;
            }
            const Rect& tr = kTargets[r() % std::size(kTargets)];
            Message m;
            m.codeX = m.mouseX = x0 + tr.x + Between(r, 0, tr.w - 1);
            m.codeY = m.mouseY = y0 + tr.y + Between(r, 0, tr.h - 1);
            m.id = kMsgMouseMove;
            s.Post(m);
            const int what = int(r() % 5);
            if (what <= 2) {
                m.id = kMsgLeftDown;
                s.Post(m);
                if (what == 2)  // a drag
                    for (int k = Between(r, 1, 3); k > 0; --k) {
                        m.id = kMsgMouseMove;
                        m.codeY = m.mouseY = y0 + Between(r, 100, 460);
                        s.Post(m);
                    }
                m.id = kMsgLeftUp;
                s.Post(m);
            } else if (what == 3) {
                m.id = kMsgRightDown;
                m.qualifier = kModRight;
                s.Post(m);
                m.id = kMsgRightUp;
                s.Post(m);
            }
        }
        if (c % 4 == 3) {  // Escape: nothing in the original's window, the exit button's key with HD+ (wzx_HW, 0x52dda0)
            Message k;
            k.codeX = kKeyEscape;
            for (int id : {kMsgKeyDown, kMsgKeyUp}) {
                k.id = id;
                s.Post(k);
            }
        }
        s.escapeWhenDone = true;
        s.escapeKey = 28;
        const uint32_t clock0 = uint32_t(r());
        uistand::g_clock = clock0;
        bool ran = built;
        // The restored entry bytes took the coverage int3 out: the entry counts as reached here.
        if (built) cov::Visit(ql::kDoQuestLog);
        if (built && !Guarded([&] { ref::CallFast<void>(ql::kDoQuestLog, local); })) {
            ran = false;
            ++faults;
        }
        uistand::g_clock = clock0;
        if (ran) DoQuestLog(s.world, log, local);
        s.escapeKey = kKeyEscape;
        // The image's quests freed (their virtual destructors: the texts and the vectors), the vectors put back.
        for (uint8_t* q : imageQuests)
            if (q) {
                void** vt = *reinterpret_cast<void***>(q);
                reinterpret_cast<void*(__thiscall*)(void*, int)>(vt[0])(q, 1);
            }
        std::memcpy(game + ql::kHuts, saved, 32);
        ++cases;
        if (!ran) {
            if (bad++ < 8) test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": the image faulted or a quest was not built");
            continue;
        }
        const std::string d = s.Compare();
        if (s.Refused()) {
            ++refused;
            ++refusedAt[s.world.refusedAt];
            if (std::getenv("H3_TRACE"))
                for (const h3::map::SeerHut& h : o.seerHuts)
                    if (h.quest >= 0) {
                        const std::string name = t.seerHut.names[h.name];
                        if (!h3::ui::advmap::QuestLogText(o.quests[size_t(h.quest)], ctx, &name))
                            std::printf("    hut quest type %d variant %d not reproduced\n", o.quests[size_t(h.quest)].type,
                                        o.quests[size_t(h.quest)].textVariant);
                    }
            if (std::getenv("H3_TRACE"))
                for (const h3::map::QuestGuard& q : o.questGuards)
                    if (q.quest >= 0 && !h3::ui::advmap::QuestLogText(o.quests[size_t(q.quest)], ctx, nullptr)) {
                        const auto f = h3::ui::advmap::QuestLogFormat(o.quests[size_t(q.quest)], ctx);
                        std::printf("    guard quest type %d variant %d not reproduced: '%s'\n", o.quests[size_t(q.quest)].type,
                                    o.quests[size_t(q.quest)].textVariant, f ? f->c_str() : "?");
                    }
            continue;
        }
        for (const h3::map::SeerHut& h : o.seerHuts) lines += h.quest >= 0 && (h.visited >> local & 1);
        for (const h3::map::QuestGuard& q : o.questGuards) lines += q.quest >= 0 && (q.visited >> local & 1);
        if (!d.empty() && bad == 0 && std::getenv("H3_DUMP")) {
            auto dump = [](const std::vector<uint16_t>& px, const char* path) {
                FILE* f = std::fopen(path, "wb");
                uint8_t h[54] = {'B', 'M'};
                const uint32_t size = 54 + 2400 * 600;
                std::memcpy(h + 2, &size, 4);
                h[10] = 54, h[14] = 40;
                const int32_t w = 800, hh = -600;
                std::memcpy(h + 18, &w, 4);
                std::memcpy(h + 22, &hh, 4);
                h[26] = 1, h[28] = 24;
                std::fwrite(h, 1, 54, f);
                for (size_t i = 0; i < 800 * 600; ++i) {
                    const uint16_t c = px[i];
                    const uint8_t b[3] = {uint8_t((c & 0x1f) << 3), uint8_t(((c >> 5) & 0x3f) << 2), uint8_t(((c >> 11) & 0x1f) << 3)};
                    std::fwrite(b, 1, 3, f);
                }
                std::fclose(f);
            };
            dump(s.st.refShots.empty() ? s.st.refScreen : s.st.refShots[0], "ql_ref.bmp");
            dump(s.st.myShots.empty() ? s.st.myScreen : s.st.myShots[0], "ql_my.bmp");
        }
        if (!d.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": " + d);
    }
    std::printf("  %d quest logs (%d not reproduced), about %d quests met, %d image faults\n", cases, refused, lines, faults);
    for (const auto& [line, k] : refusedAt) std::printf("  refused at line %d: %d\n", line, k);
    std::printf("  %d with an edited seerhut.txt (the log formats empty: the oor recheck)\n", editedCases);
    CHECK(cases > 0);
    CHECK_EQ(bad, 0);
}

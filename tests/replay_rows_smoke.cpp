// The list of a recording names each thing the player can do by its cause (src/app/replay/watcher.cpp). A game of three
// days on a map of our own (tests/deeds_map.h) is played through the control pipe and recorded: every deed below is
// done once, by clicks and keys. The viewer then makes the recording's list, and its rows must be exactly the ones
// written beside the deeds, in their order: an unnamed change, a false event or a row for a save or a look fails.
// The first day's save is then played on another way. One list serves all the saves: looked at one after another it goes on
// from what is the same, and must be the list that is made in one go.
//
//   h3_replay_rows_smoke <h3_game.exe> [keep]
//
// Exit 0 passed, 1 failed, 77 skipped (no game data). Idle priority, H3_AV_MUTE=1, ended by its own handle.
#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

#include "app/control/json.h"
#include "app/control/pipe.h"
#include "app/replay/entries.h"
#include "app/replay/index_file.h"
#include "app/replay/store.h"
#include "deeds_map.h"
#include "replay_rig.h"
#include "replay_walk.h"
#include "test.h"

namespace fs = std::filesystem;
using test::Json;
using app::replay::Entry;
using test::Pipe;
using test::Process;

namespace {

int failures = 0;
void Check(bool ok, const std::string& what) {
    std::printf("  %s %s\n", ok ? "ok  " : "FAIL", what.c_str());
    std::fflush(stdout);
    if (!ok) ++failures;
}
std::string Quote(const std::string& s) { return "\"" + s + "\""; }

// A row that is expected: its sign and, where it matters, `sub`, the hero and the town.
struct Row {
    Entry::What what;
    int sub = -1, hero = -1, town = -1;
    int lines = 0;  // of its text, after the first; 0: not looked at
};
// What is done, as orders of the control API, and the rows that come of it. The places are of a screen of 800x600.
//   go X Y [HERO]   select HERO   w WIDGET   c X Y   right X Y   yes   no   key NAME   end
struct Deed {
    const char* name;
    std::vector<const char*> orders;
    std::vector<Row> rows;
};

// The buildings of an Inferno's, a Necropolis' and a Conflux' screen, the things of the hero's screen.
#define HERO_IN_TOWN "c 270 515"
#define GARRISON_HERO "c 270 420"
#define LEAVE "w 30720"
#define OK "w 30722"

std::vector<Deed> Deeds() {
    using namespace deeds;
    constexpr int kTown1 = 1, kTown2 = 2, kNecropolis = 3, kConflux = 4, kCastle = 5;
    constexpr int kImps = 43, kPikemen = 0;
    return {
        {"a town with a gift", {"go 5 6", "yes"}, {{Entry::kTownGate, 3, kOrrin, kTown1}}},
        {"a spell book, the guild's spells", {"c 745 170", "yes", LEAVE}, {{Entry::kBook, -1, kOrrin, kTown1}, {Entry::kTownGift, 1, kOrrin, kTown1}}},
        {"a stack upgraded", {"c 518 515", "c 518 515", "w 300", "yes"}, {{Entry::kUpgraded, -1, kOrrin, kTown1}}},
        {"a machine", {"c 750 328", OK, "yes"}, {{Entry::kMachine, -1, kOrrin, kTown1}}},
        {"two stacks joined", {"c 326 515", "c 388 515"}, {{Entry::kPrepared, -1, kOrrin, -1, 1}}},
        {"troops into the garrison", {"c 450 515", "c 330 420"}, {{Entry::kMeeting, -1, kOrrin, kTown1}}},
        {"resources traded", {"c 590 328", "c 256 360", "c 460 200", "c 460 501", "c 460 501", "w 5"}, {{Entry::kTrade}}},
        {"resources given", {"w 17", "c 256 360", "c 460 120", "c 460 501", "w 5", OK}, {{Entry::kGift, kBlue}}},
        // What is done to one hero with nothing gained is one row of what is changed in the end: the artifact put together and taken apart is not told.
        {"an artifact put together", {HERO_IN_TOWN, HERO_IN_TOWN, "right 404 163", "yes"}, {{Entry::kPrepared, -1, kOrrin, -1, 3}}},
        {"taken apart", {"right 404 163", "yes"}, {}},
        {"a stack split", {"c 174 525", "w 127", "c 240 525", "c 446 222", "c 446 222", "c 446 222", OK}, {}},
        {"and once more", {"c 174 525", "w 127", "c 108 525", "c 446 222", OK}, {}},
        {"an artifact taken off", {"c 404 163", "c 422 385"}, {}},
        {"the other formation", {"w 124"}, {}},
        {"a stack dismissed", {"c 240 525", "c 240 525", "w 30723", "yes"}, {{Entry::kDismissed, -1, kOrrin}}},
        {"a stack moved", {"c 306 525", "c 372 525", LEAVE}, {{Entry::kPrepared, -1, kOrrin, -1, 1}}},
        {"the castle gate", {"c 270 218", "c 390 228", OK, "yes"}, {{Entry::kGate, -1, kOrrin}, {Entry::kTownGift, 0, kOrrin, kTown2}}},
        {"a hero into the garrison", {HERO_IN_TOWN, GARRISON_HERO}, {{Entry::kGarrison, -1, -1, kTown2}}},
        {"troops recruited in a town", {"c 686 284", "w 532", OK}, {{Entry::kTroops, kImps, -1, kTown2}}},
        {"a hero hired", {"c 142 262", "w 12", "yes", LEAVE}, {{Entry::kNewHero}, {Entry::kTownGift, 0, -1, kTown2}}},
        {"a hero dismissed", {"go 14 9", "key enter", "w 129", "yes"}, {{Entry::kHeroDismissed}}},
        {"creatures transformed", {"go 21 6 1", "c 302 284", "w 143", "w 144", "w 145", LEAVE}, {{Entry::kTownGate, 4, kValeska, kNecropolis}, {Entry::kTransformed, -1, kValeska, kNecropolis}}},
        {"an artifact bought", {"go 29 6 2", "c 334 306", "c 256 360", "c 544 205", "w 5"}, {{Entry::kTownGate, 8, kEdric, kConflux}, {Entry::kArtifactBought, -1, kEdric, kConflux}}},
        {"an artifact sold", {"w 19", "c 165 435", "c 543 370", "w 5", OK}, {{Entry::kArtifactSold, -1, kEdric, kConflux}}},
        {"a skill learned", {"c 238 218", "w 104", "w 124", "w 116"}, {{Entry::kLearned, -1, kEdric, kConflux}}},
        {"a building", {"c 768 510", "c 110 280", "c 205 170", "yes", LEAVE}, {{Entry::kBuilding, 14, -1, kCastle}}},
        {"a hill fort", {"go 14 16 4", "c 209 312", "c 285 312", OK}, {{Entry::kObject, -1, kTyris}, {Entry::kUpgraded, -1, kTyris}}},
        {"a sacrifice", {"go 18 16 4", "w 192", "w 256", "c 350 412", OK, "c 450 412", OK, "w 257"}, {{Entry::kObject, -1, kTyris}, {Entry::kSacrifice, -1, kTyris}}},
        {"the black market", {"go 23 16 4", "c 256 360", "c 544 205", "w 5", OK}, {{Entry::kObject, -1, kTyris}, {Entry::kArtifactBought, -1, kTyris}}},
        {"a machine of the factory", {"go 10 22 5", "yes", "w 532", OK, "w 30721"}, {{Entry::kObject, -1, kSorsha}, {Entry::kMachine, -1, kSorsha}}},
        {"troops of a dwelling", {"go 14 22 5", "yes", "w 532", OK}, {{Entry::kObject, -1, kSorsha}, {Entry::kRecruited, -1, kSorsha}}},
        {"a level", {"go 17 23 5", "c 460 345", OK, "c 350 412", OK}, {{Entry::kObject, -1, kSorsha}, {Entry::kLevel, -1, kSorsha}}},
        {"an event of the map", {"go 19 24 5", "yes"}, {{Entry::kEvent, -1, kSorsha}}},
        {"monsters that join", {"go 21 26 5", "yes"}, {{Entry::kJoined, kPikemen, kSorsha}}},
        {"a hero sent to sleep", {"select 1", "key z"}, {{Entry::kSleep, 1, kValeska}}},
        {"and woken", {"select 1", "key w"}, {{Entry::kSleep, 0, kValeska}}},
        {"a save", {"key s", "key enter", "yes"}, {}},
        // The day's own things come before anything is done in it.
        {"a day, a town's event", {"end", "yes", "yes"}, {{Entry::kTurnOver}, {Entry::kIncome}, {Entry::kEvent, kRed, -1, kCastle}}},
        {"a prison", {"go 21 9 1", "go 9 25 5", "yes"}, {{Entry::kObject, -1, kSorsha}, {Entry::kFreed, -1, kAdela}}},
        {"troops sold", {"go 28 16 4", "c 174 158", "c 543 370", "w 7", "w 5", OK}, {{Entry::kObject, -1, kTyris}, {Entry::kTroopsSold, -1, kTyris}}},
        {"a walk between two preparations", {"select 4", "key enter", "w 124", LEAVE, "go 27 17 4", "key enter", "w 122", LEAVE}, {{Entry::kPrepared, -1, kTyris, -1, 1}, {Entry::kPrepared, -1, kTyris, -1, 1}}},
        {"a boat", {"go 7 29 9", "go 5 28 9", "yes"}, {{Entry::kObject, -1, kAdela}, {Entry::kBoat, -1, kAdela}}},
        {"a hero out of the garrison", {"c 770 262", "c 770 262", GARRISON_HERO, HERO_IN_TOWN, LEAVE}, {{Entry::kGarrison, -1, -1, kTown2}}},
        {"a spell", {"select 0", "key c", "c 234 125", "yes"}, {{Entry::kSpell, 3, kOrrin}}},
        {"a day, the map's event", {"end", "yes", "yes"}, {{Entry::kTurnOver}, {Entry::kIncome}, {Entry::kEvent, kRed}}},
        {"digging", {"select 1", "key d", "yes"}, {{Entry::kDig, -1, kValeska}}},
        {"another save", {"key s", "key enter", "yes", "yes"}, {}},
    };
}

std::string RowName(const Entry& e) {
    return std::to_string(int(e.what)) + " sub " + std::to_string(e.sub) + " hero " + std::to_string(e.hero) + " town " + std::to_string(e.town) +
           " at " + std::to_string(e.step) + ": " + e.words + " | " + e.text;
}

int Run(const std::string& exe, bool keep) {
    std::string reference;
    if (const char* e = std::getenv("H3_GOG_EXE")) reference = e;
#ifdef H3_GOG_EXE
    if (reference.empty()) reference = H3_GOG_EXE;
#endif
    const std::string original = test::OriginalDir();
    if (original.empty() || !fs::exists(reference)) {
        std::printf("SKIP: no game data (H3_ORIGINAL_DIR, H3_GOG_EXE)\n");
        return 77;
    }
    SetConsoleOutputCP(CP_UTF8);
    SetEnvironmentVariableA("H3_AV_MUTE", "1");
    std::error_code ec;
    const fs::path root = fs::temp_directory_path(ec) / test::TempName("h3_replay_rows_smoke");
    fs::remove_all(root, ec);
    for (const char* folder : {"Maps", "Mods", "games"}) fs::create_directories(root / folder, ec);
    std::ofstream(root / "Maps" / "Deeds.h3m", std::ios::binary) << deeds::MakeMap();
    const auto command = [&](const char* log, const std::string& more) {
        return Quote(exe) + " --game " + Quote(original) + " --exe " + Quote(reference) + " --user " + Quote(root.string()) + " --mods " +
               Quote((root / "Mods").string()) + " --hidden --nosound --resolution 800x600 --log " + Quote((root / log).string()) + " " + more;
    };

    const fs::path firstDay = root / "first_day.sav";
    const std::vector<Deed> deeds = Deeds();
    // What the same day's save goes on with, and its save over the one it was loaded from.
    const std::vector<const char*> otherWay{"select 1", "key d", "yes", "end", "yes", "yes", "go 21 9 1", "go 9 25 5", "yes", "key s", "key enter", "yes", "yes"};
    const std::string pipe = "h3rows_" + std::to_string(GetCurrentProcessId());
    {
        Process game;
        Check(game.Start(command("game.log", "--time-limit 900000 --maps " + Quote((root / "Maps").string()) + " --map Deeds.h3m --seed 1 --control " + pipe +
                                                 " --record " + Quote((root / "rec").string()))),
              "the game starts");
        Pipe p(pipe);
        const auto saved = [&] {
            std::vector<fs::path> files;
            for (const auto& e : fs::directory_iterator(root / "games", ec))
                if (e.path().stem() == "NEWGAME") files.push_back(e.path());
            return files;
        };
        Check(p.Connect() && p.Waits("menu", 60000) && p.Click(620, 70, "menu") && p.Click(650, 70, "menu") && p.Click(495, 553, "adventure") && p.Order("yes").empty(),
              "a new game on our map");
        for (const Deed& d : deeds) {
            std::string wrong;
            for (const char* order : d.orders)
                if (wrong = p.Order(order); !wrong.empty()) {
                    wrong = std::string(order) + ": " + wrong + "\n    " + p.Window();
                    break;
                }
            Check(wrong.empty(), d.name + (wrong.empty() ? "" : ": " + wrong));
            if (!wrong.empty()) break;
            if (std::string(d.name) == "a save" && saved().size() == 1) fs::copy_file(saved()[0], firstDay, ec);
        }
        p.Call("app.quit");
        Check(game.Ended(60000), "the game ends");
    }
    {
        fs::remove_all(root / "games", ec);
        fs::create_directories(root / "games", ec);
        fs::copy_file(firstDay, root / "games" / "FIRSTDAY.GM1", ec);
        Process game;
        Pipe p(pipe);
        Check(!ec, "the first day's save is there: " + ec.message());
        Check(game.Start(command("branch.log", "--time-limit 900000 --control " + pipe + " --record " + Quote((root / "rec").string()))) && p.Connect() &&
                  p.Waits("menu", 60000),
              "the game starts again");
        // The only save of the list is chosen already.
        Check(p.Click(660, 190, "menu") && p.Click(640, 70, "menu") && p.Click(510, 553, "adventure"), "the first day's save is loaded");
        std::string wrong;
        for (const char* order : otherWay)
            if (wrong = p.Order(order); !wrong.empty()) {
                wrong = std::string(order) + ": " + wrong + "\n    " + p.Window();
                break;
            }
        Check(wrong.empty(), "another way from it" + (wrong.empty() ? "" : ": " + wrong));
        p.Call("app.quit");
        Check(game.Ended(60000), "the game ends again");
    }

    fs::path recording;
    for (const auto& e : fs::directory_iterator(root / "rec", ec))
        if (e.path().extension() == ".h3r") recording = e.path();
    std::vector<app::replay::SaveMark> saves;
    {
        app::replay::Store store;
        if (store.Open(recording.string(), false))
            for (app::replay::SaveMark& m : store.Saves())
                if (!m.automatic) saves.push_back(std::move(m));
    }
    Check(saves.size() == 3, "one recording with three saves: " + std::to_string(saves.size()));
    if (saves.size() != 3) return std::printf("kept: %s\n", root.string().c_str()), 1;
    // The list for that save, with the index as it stands; `from`: the step it went on from. A checkpoint may be given up for an earlier one:
    // an artifact that lets a hero see further is bought on day 1, and what it shows is seen at a load, but not in the game that goes on.
    int runs = 0, from = 0;
    const auto made = [&](const char* what, const app::replay::SaveMark& save) {
        char id[64];
        std::snprintf(id, sizeof id, "%016llx:%u", static_cast<unsigned long long>(save.hash), save.id);
        const std::string name = "list" + std::to_string(++runs) + ".log";
        {
            Process viewer;
            Check(viewer.Start(command(name.c_str(), "--time-limit 600000 --replay " + Quote(recording.string()) + " --replay-save " + id + " --replay-index")) &&
                      viewer.Ended(620000),
                  std::string(what) + ": the list is made");
        }
        std::ifstream f(root / name, std::ios::binary);
        const std::string said((std::istreambuf_iterator<char>(f)), {});
        for (const char* parted : {"goes another way", "is not this one's", "differs from the recording", "without a cause"})
            Check(!said.empty() && said.find(parted) == std::string::npos, std::string(what) + ": nothing \"" + parted + "\"");
        constexpr const char* kFrom = "the list goes on from step ";
        const size_t at = said.find(kFrom);
        from = at == std::string::npos ? -1 : std::atoi(said.c_str() + at + std::strlen(kFrom));
        std::vector<Entry> list;
        for (const auto& e : fs::recursive_directory_iterator(root, ec)) {
            if (e.path().filename() != "index.txt") continue;
            std::ifstream in(e.path(), std::ios::binary);
            app::replay::IndexFile index;
            Check(index.Read(std::string((std::istreambuf_iterator<char>(in)), {})) && index.done, std::string(what) + ": to its end");
            for (const auto& l : index.lines)
                if (l.kind == app::replay::IndexLine::kEntry) app::replay::Tell(list, l.entry);
        }
        return list;
    };
    const auto same = [](const std::string& what, const std::vector<Entry>& a, const std::vector<Entry>& b) {
        size_t i = 0;
        while (i < a.size() && i < b.size() && app::replay::EntryLine(a[i]) == app::replay::EntryLine(b[i])) ++i;
        const bool ok = !a.empty() && i == a.size() && i == b.size();
        Check(ok, what + ": the same " + std::to_string(b.size()) + " rows as in one go");
        if (!ok) std::printf("    row %d of %d\n    %s\n    %s\n", int(i), int(a.size()), i < a.size() ? RowName(a[i]).c_str() : "none", i < b.size() ? RowName(b[i]).c_str() : "none");
    };
    const auto forget = [&] {
        for (const auto& e : fs::directory_iterator(root, ec))
            if (fs::exists(e.path() / "replay_index", ec)) fs::remove_all(e.path() / "replay_index", ec);
        fs::remove_all(root / "replay_index", ec);
    };
    const std::vector<Entry> all = made("three days", saves[1]);
    Check(from == 0, "three days: from the beginning");
    forget();
    const std::vector<Entry> other = made("the other way", saves[2]);
    Check(from == 0, "the other way: from the beginning");
    forget();
    made("one day", saves[0]);
    Check(from == 0, "one day: from the beginning");
    same("three days after one", made("three days after one", saves[1]), all);
    Check(from > 0, "three days after one: goes on from step " + std::to_string(from));
    same("the other way after them", made("the other way after them", saves[2]), other);
    Check(from > 0, "the other way after them: goes on from step " + std::to_string(from));
    same("three days again", made("three days again", saves[1]), all);
    Check(from > 0, "three days again: goes on from step " + std::to_string(from));
    // The borders of the days and the other player's turns are not of the player's doing; the ways are of the orders.
    const auto isOwn = [](const Entry& e) { return e.kind != Entry::kDay && e.kind != Entry::kMove && e.what != Entry::kFlag && e.what != Entry::kRules; };
    std::vector<Entry> rows;
    std::copy_if(all.begin(), all.end(), std::back_inserter(rows), isOwn);
    size_t at = 0;
    for (const Deed& d : deeds)
        for (const Row& want : d.rows) {
            const Entry got = at < rows.size() ? rows[at] : Entry{};
            ++at;
            const bool same = got.what == want.what && (want.sub < 0 || got.sub == want.sub) && (want.hero < 0 || got.hero == want.hero) && (want.town < 0 || got.town == want.town);
            Check(same, std::string("row: ") + d.name + " = " + RowName(got) + (same ? "" : " (wanted " + std::to_string(int(want.what)) + ")"));
            Check(!got.words.empty() && !got.text.empty(), std::string("row: ") + d.name + ": has its words");
            if (want.lines) {
                const int lines = int(std::count(got.text.begin(), got.text.end(), Entry::kLine));
                Check(lines == want.lines, std::string("row: ") + d.name + ": " + std::to_string(lines) + " of " + std::to_string(want.lines) + " things done");
            }
        }
    for (; at < rows.size(); ++at) Check(false, "a row nobody made: " + RowName(rows[at]));
    for (const std::vector<Entry>* list : {&all, &other})
        for (int day = 1; day <= list->back().day; ++day) {  // the other way has two
            const std::string wrong = app::replay::Unreachable(*list, day);
            Check(wrong.empty() && !app::replay::DayRows(*list, day).empty(), "day " + std::to_string(day) + ": every row has a place of its own, and a jump to it marks it" + (wrong.empty() ? "" : ": " + wrong));
        }
    test::WalkList(
        root,
        [&](const std::string& commands, const char* log) {
            char id[64];
            std::snprintf(id, sizeof id, "%016llx:%u", static_cast<unsigned long long>(saves[1].hash), saves[1].id);
            std::ofstream(root / "commands.txt") << commands;
            Process viewer;
            return viewer.Start(command(log, "--time-limit 600000 --replay " + Quote(recording.string()) + " --replay-save " + id + " --replay-commands " + Quote((root / "commands.txt").string()))) && viewer.Ended(620000);
        },
        [](bool ok, const std::string& what) { Check(ok, what); });
    if (failures || keep) std::printf("kept: %s\n", root.string().c_str());
    else fs::remove_all(root, ec);
    std::printf("%d failures\n", failures);
    return failures ? 1 : 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::printf("usage: h3_replay_rows_smoke <h3_game.exe> [keep]\n");
        return 1;
    }
    return Run(fs::absolute(argv[1]).make_preferred().string(), argc > 2);
}

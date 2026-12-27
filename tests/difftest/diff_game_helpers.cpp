// Diff tests of the small game.cpp helpers (homm3-decomp src/game.cpp): game::game against a default play::GameState
// (the whole game object), game::giveArmy, playerData::findTown, game::isLastHuman and playerData::getName. Each runs
// the image's function and ours on the same input; the inputs take every threshold of the function (K-1, K, K+1), the
// fields' limits and out-of-range values.
#include <array>
#include <cstdio>
#include <cstring>
#include <random>
#include <string>

#include "difftest/h3m_objects_stand.h"
#include "difftest/whole_compare.h"
#include "h3/game/hero_state.h"
#include "h3/game/victory.h"
#include "h3/play/game_state.h"
#include "h3/ui/screens/town_screen.h"
#include "test.h"

namespace {

namespace a {
constexpr ref::Addr kGiveArmy = {0x4ca000, 0};    // thiscall game::giveArmy(armyGroup*, type, count, slot)
constexpr ref::Addr kFindTown = {0x4ba6d0, 0};    // thiscall playerData::findTown(id) -> int
constexpr ref::Addr kIsLastHuman = {0x4ce910, 0};  // thiscall game::isLastHuman(gamePos) -> bool
constexpr ref::Addr kGetName = {0x4baa70, 0};     // thiscall playerData::getName() -> char*
constexpr ref::Addr kGeneralText = {0x6a5dc4, 0};  // TTextResource* g_generalText
constexpr ref::Addr kColours = {0x6a7e60, 0};      // char* g_colors[8]
constexpr ref::Addr kNew = {0x617492, 0};          // operator new
constexpr uint32_t kPlayers = 0x20ad0, kPlayerSize = 0x168, kHuman = 0xe2, kName = 0xcc, kTownCount = 0x3e,
                   kTownIds = 0x40;
constexpr int kDefaultPlayerName = 469;  // genrltxt.txt: a computer player's default name
}  // namespace a

uint8_t* New(size_t n) {
    uint8_t* p = static_cast<uint8_t*>(ref::CallCdecl<void*>(a::kNew, unsigned(n)));
    std::memset(p, 0, n);
    return p;
}

std::string Str(int64_t v) { return std::to_string(v); }

}  // namespace

// game::game GOG 0x4cdf20 (h3mtest::NewGame: operator new, zeroed, the constructor) against a default GameState
// (NewMapGame::NewMapGame and the members' initializers): every field the constructor's own body writes, through the
// whole-structure layout's "game" region. A chosen part, for the reason Diff_FreshGameCampaign gives: no game is played
// as game::game leaves it (newMap or a load fills the object first, and those are compared whole by their own tests);
// the members' constructors (the map, the players, the heroes: about 200 differences of zeroed against our defaults) are
// what newMap and the load overwrite.
TEST(Diff_FreshGameObject) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    uint8_t* g = h3mtest::NewGame();
    h3::play::GameState st;
    std::string why;
    const wholecmp::Flat ours = wholecmp::FlattenOurs(st, {}, &why);
    if (ours.regions.empty()) {
        test::Fail(__FILE__, __LINE__, "our fresh state did not flatten: " + why);
        return;
    }
    const wholecmp::Flat image = wholecmp::FlattenImage(g);
    const auto game = [](const wholecmp::Flat& f) -> const wholecmp::Region* {
        auto it = f.index.find("game");
        return it == f.index.end() ? nullptr : &f.regions[it->second];
    };
    const wholecmp::Region* ig = game(image);
    const wholecmp::Region* og = game(ours);
    // game::game's writes (homm3-decomp include/game.h offsets): the grail-asked latch, the difficulty rating, the new
    // campaign flag, the save name, the disabled players, the date, the grail, the game version, the cheater and
    // tutorial flags, the setup options, the heroes' availability and pools, the artifacts used and banned, the info,
    // tent and cartographer flags and masks, the obelisks, the current rumour and the rumours used.
    struct Range {
        const char* what;
        size_t at, size;
    };
    static const Range kWrites[] = {
        {"grailAsked", 0x90, 1},          {"difficultyRating", 0x1f454, 2}, {"newCampaignStarted", 0x1f4d4, 1},
        {"saveFileName", 0x1f4d5, 0x15f}, {"playerDisabled", 0x1f636, 8},   {"date", 0x1f63e, 6},
        {"grail", 0x1f690, 7},            {"gameVersion", 0x1f698, 4},      {"cheater, tutorial", 0x1f69c, 2},
        // The setup but the starting heroes (+0x1a4, 0x20 bytes): game::game zeroes them, our GameStart holds -1 —
        // the lobby's setup init writes -1 there (TSingleSelectionWindow, homm3-decomp singleselectionwindow.cpp)
        // before any newMap, and our headless entries (the tests, the campaign's start) rely on that value.
        {"setup", 0x1f6a0, 0x1a4},        {"setup tail", 0x1f864, 0x8},        {"heroAvailability", 0x4df18, 156}, {"heroPoolMap", 0x4dfb4, 156 * 4},
        {"artifactUsed", 0x4e224, 0x90},  {"artifactDisabled", 0x4e2b4, 0x90}, {"infoFlags", 0x4e344, 32},
        {"tents", 0x4e364, 8},            {"cartographerMasks", 0x4e36c, 6}, {"cartographerFlags", 0x4e372, 3},
        {"obelisks", 0x4e3e8, 0x31},      {"currentRumour", 0x4e419, 0x12d}, {"rumourState", 0x4e546, 0x100},
    };
    if (!ig || !og || ig->bytes.size() < 0x4e646 || og->bytes.size() < 0x4e646) {
        test::Fail(__FILE__, __LINE__, "no game region in the layout");
        return;
    }
    std::string d;
    size_t compared = 0;
    for (const Range& r : kWrites)
        for (size_t i = r.at; i < r.at + r.size; ++i) {
            ++compared;
            const uint8_t keep = uint8_t(~(ig->ignore[i] | og->ignore[i]));
            if (((ig->bytes[i] ^ og->bytes[i]) & keep) == 0) continue;
            char t[96];
            std::snprintf(t, sizeof t, "%s+0x%zx: image %02x ours %02x; ", r.what, i - r.at, ig->bytes[i], og->bytes[i]);
            if (d.size() < 3000) d += t;
        }
    if (!d.empty()) test::Fail(__FILE__, __LINE__, "the fresh game object: " + d);
    std::printf("  fresh game: %zu bytes of game::game's writes compared\n", compared);
}

// game::giveArmy GOG 0x4ca340: random armies (empty slots -1, other negative types, repeated types, full armies) with
// slots -2..6, the slots past the army (7: types[7] lands in counts[0]; 13, 14, up to the end of the hero record) and
// type/count limits. The army lies in a hero record (+0x91): the window is the record's rest (0x401 bytes) of random
// bytes, compared whole. A write past the record is refused (only slots beyond it).
TEST(Diff_GiveArmy) {
    std::mt19937 r(4242);
    constexpr size_t kWindow = 0x492 - 0x91;  // the hero record from its army to its end
    uint8_t* army = New(0x1000);
    int runs = 0, bad = 0, refused = 0;
    std::array<int, 5> branch{};  // slot, same type, empty slot, nothing, a slot past the army
    for (int it = 0; it < test::Cases(20000) && bad < 5; ++it) {
        std::vector<uint8_t> bytes(kWindow);
        for (uint8_t& b : bytes) b = uint8_t(r());
        for (int i = 0; i < 7; ++i) {
            const uint32_t k = r() % 6;
            const int32_t t = k == 0 ? -1 : k == 1 ? int32_t(r() % 3) - 3 : k == 2 ? int32_t(r()) : int32_t(r() % 5);
            const int32_t c = r() % 4 == 0 ? int32_t(r()) : int32_t(r() % 100) - 2;
            std::memcpy(bytes.data() + 4 * i, &t, 4);
            std::memcpy(bytes.data() + 0x1c + 4 * i, &c, 4);
        }
        static const int32_t kSlots[] = {-2, -1, -1, -1, 0, 1, 5, 6, 7, 8, 13, 14, 100, 248, 249,
                                         int32_t(0x80000000), 0x7fffffff};
        const int32_t slot = r() % 3 ? kSlots[r() % 17] : int32_t(r() % 260);
        static const int32_t kTypes[] = {-1, 0, 1, 4, 0x7fffffff, int32_t(0x80000000), -2};
        const int32_t type = r() % 2 ? int32_t(r() % 5) : kTypes[r() % 7];
        static const int32_t kCounts[] = {0, 1, -1, 0x7fffffff, int32_t(0x80000000)};
        const int32_t count = r() % 2 ? int32_t(r() % 50) : kCounts[r() % 5];
        std::vector<uint8_t> ours = bytes;
        if (!h3::game::GiveArmy(ours.data(), ours.size(), type, count, slot)) {
            ++refused;
            continue;
        }
        if (slot >= 7) ++branch[4];
        else if (slot >= 0) ++branch[0];
        else {
            int k = 3;
            for (int i = 0; i < 7; ++i)
                if (int32_t(h3mtest::U32At(bytes.data() + 4 * i)) == type) { k = 1; break; }
            if (k == 3)
                for (int i = 0; i < 7; ++i)
                    if (int32_t(h3mtest::U32At(bytes.data() + 4 * i)) < 0) { k = 2; break; }
            ++branch[size_t(k)];
        }
        std::memcpy(army, bytes.data(), kWindow);
        ref::CallThis<void>(a::kGiveArmy, static_cast<void*>(army), static_cast<void*>(army), type, count, slot);
        ++runs;
        if (std::memcmp(army, ours.data(), kWindow)) {
            ++bad;
            test::Fail(__FILE__, __LINE__, "giveArmy it " + Str(it) + " type " + Str(type) + " count " + Str(count) +
                                               " slot " + Str(slot));
        }
    }
    std::printf("  giveArmy %d (slot %d, same type %d, empty slot %d, none %d, past the army %d), refused %d (past the "
                "hero record)\n", runs, branch[0], branch[1], branch[2], branch[3], branch[4], refused);
    CHECK(branch[0] > 0 && branch[1] > 0 && branch[2] > 0 && branch[3] > 0 && branch[4] > 0);
}

// playerData::findTown GOG 0x4baa10 and game::isLastHuman GOG 0x4cec50 on the image's game object: random town lists
// (counts -128..127: past the model's 48 and the record's 72 entries the reads go on into the following fields,
// duplicate and negative ids, the id -1) over a random whole player record, and human flags with positions -9..9.
// Refused: an index that reads the shipyards' vector (+0x8c..+0x9b: heap pointers in the original).
TEST(Diff_PlayerHelpers) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    uint8_t* g = h3mtest::NewGame();
    std::mt19937 r(777);
    int towns = 0, last = 0, bad = 0, refused = 0, past = 0;
    for (int it = 0; it < test::Cases(20000) && bad < 5; ++it) {
        // findTown.
        uint8_t* pd = g + a::kPlayers;
        h3::map::PlayerState ps;
        h3::map::PlayerTowns pt;
        std::array<uint8_t, a::kPlayerSize> record;
        for (uint8_t& b : record) b = r() % 4 ? uint8_t(r() % 6) : uint8_t(r());
        static const int kCounts[] = {-1, 0, 1, 2, 7, 47, 48, 49, 71, 72, 73, 75, 76, 91, 92, 126, 127, -128};
        const int count = r() % 2 ? int(r() % 8) : kCounts[r() % 18];
        ps.townCount = int8_t(count);
        record[a::kTownCount] = uint8_t(count);
        for (int i = 0; i < 48; ++i) pt.towns[size_t(i)] = int8_t(record[a::kTownIds + i]);
        std::memcpy(pd, record.data(), record.size());
        static const int kIds[] = {-1, 0, 1, 5, 127, -128, 255, 0x7fffffff};
        const int id = r() % 2 ? int(r() % 6) : kIds[r() % 8];
        const std::optional<int> o = h3::ui::screens::FindTown(ps, pt, id, record.data());
        if (!o) {
            ++refused;
        } else {
            ++towns;
            if (*o >= 48) ++past;
            const int i = ref::CallThis<int>(a::kFindTown, static_cast<void*>(pd), id);
            if (i != *o) {
                ++bad;
                test::Fail(__FILE__, __LINE__, "findTown it " + Str(it) + " id " + Str(id) + " count " + Str(count) +
                                                   ": " + Str(i) + "/" + Str(*o));
            }
        }
        std::memset(pd, 0, record.size());
        // isLastHuman.
        h3::play::GameState st;
        for (int p = 0; p < 8; ++p) {
            const uint8_t human = r() % 3 == 0 ? uint8_t(r() % 2 ? 1 : r()) : 0;
            st.game.players[size_t(p)].human = human;
            g[a::kPlayers + a::kPlayerSize * uint32_t(p) + a::kHuman] = human;
        }
        const int pos = int(r() % 19) - 9;
        const bool ol = h3::game::IsLastHuman(st.game, pos);
        const bool il = ref::CallThis<uint8_t>(a::kIsLastHuman, static_cast<void*>(g), pos) != 0;
        ++last;
        if (ol != il) {
            ++bad;
            test::Fail(__FILE__, __LINE__, "isLastHuman it " + Str(it) + " pos " + Str(pos));
        }
    }
    std::printf("  findTown %d (found past the model's 48: %d; refused %d: reads of the shipyards' vector), "
                "isLastHuman %d\n", towns, past, refused, last);
}

// playerData::getName GOG 0x4badb0: a computer named like genrltxt 469 and a human named "Player", in other cases
// (the original compares with _strcmpi), and other names; the result and the renamed record.
TEST(Diff_PlayerName) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    std::mt19937 r(31337);
    const std::string computer = "Computer";
    // A fake TTextResource: the text vector's _First at +0x20, line kDefaultPlayerName the computer's name.
    uint8_t* text = New(0x40);
    char** lines = reinterpret_cast<char**>(New(sizeof(char*) * (a::kDefaultPlayerName + 1)));
    char* computerText = reinterpret_cast<char*>(New(computer.size() + 1));
    std::memcpy(computerText, computer.c_str(), computer.size());
    lines[a::kDefaultPlayerName] = computerText;
    std::memcpy(text + 0x20, &lines, 4);
    uint32_t* generalText = reinterpret_cast<uint32_t*>(uint32_t(a::kGeneralText));
    uint32_t* colours = reinterpret_cast<uint32_t*>(uint32_t(a::kColours));
    const uint32_t savedText = *generalText;
    std::array<uint32_t, 8> savedColours;
    std::memcpy(savedColours.data(), colours, 32);
    static const char* const kColourNames[8] = {"red", "blue", "tan", "green", "orange", "purple", "teal", "pink"};
    std::array<char*, 8> colourText{};
    for (int i = 0; i < 8; ++i) {
        colourText[size_t(i)] = reinterpret_cast<char*>(New(32));
        std::strcpy(colourText[size_t(i)], kColourNames[i]);
        colours[i] = uint32_t(uintptr_t(colourText[size_t(i)]));
    }
    *generalText = uint32_t(uintptr_t(text));
    h3::game::VictoryContext c;
    std::vector<std::string> general(size_t(a::kDefaultPlayerName) + 1);
    general[size_t(a::kDefaultPlayerName)] = computer;
    c.general = &general;
    c.emptyPlayerName = "Player";
    for (int i = 0; i < 8; ++i) c.playerColors[size_t(i)] = kColourNames[i];
    static const char* const kNames[] = {"Computer", "computer", "COMPUTER", "CoMpUtEr", "Computers", "Compute",
                                         "Player",   "player",   "PLAYER",   "Player1",  "",          "zed",
                                         "Ann",      "player ",  "Pl@yer",   "Computer"};
    uint8_t* pd = New(a::kPlayerSize);
    int runs = 0, bad = 0, oddColours = 0, oddRefused = 0, longCompared = 0, longRefused = 0;
    for (int it = 0; it < test::Cases(4000) && bad < 5; ++it) {
        h3::map::NewMapGame g;
        h3::map::PlayerState& ps = g.players[0];
        // GF-GAME-11: every fourth case a colour byte outside 0..7 (-128..-1, 8..127), the rest as before.
        const int8_t colour = it % 4 == 3 ? int8_t(8 + (it / 4) * 37 % 248) : int8_t(r() % 8);
        const uint8_t human = r() % 2 ? uint8_t(r() % 3) : 0;
        std::string name = kNames[r() % (sizeof kNames / sizeof kNames[0])];
        if (r() % 4 == 0 && !name.empty()) name[0] = char(r() % 2 ? 'a' + r() % 26 : 0xe0 + r() % 16);
        // OOR-12a: every fifth case colour names of 17..24 characters (a modded text table): up to 20 they fit
        // m_name[21]; longer ones the original's unbounded strcpy writes past it (refused by ours).
        const size_t colourLength = it % 5 == 1 ? size_t(17 + r() % 8) : 0;
        for (int k = 0; k < 8; ++k) {
            std::string cn = kColourNames[k];
            if (colourLength) cn.resize(colourLength, 'x');
            std::strcpy(colourText[size_t(k)], cn.c_str());
            c.playerColors[size_t(k)] = cn;
        }
        ps.owner = colour;
        ps.human = human;
        ps.name.fill(0);
        std::memcpy(ps.name.data(), name.c_str(), name.size());
        std::memset(pd, 0, a::kPlayerSize);
        pd[0] = uint8_t(colour);
        pd[a::kHuman] = human;
        std::memcpy(pd + a::kName, ps.name.data(), ps.name.size());
        c.playerNameRefused = false;
        const std::string o = h3::game::PlayerDataName(ps, c);
        if (colour < 0 || colour > 7) ++oddColours;
        if (c.playerNameRefused) {
            // Ours refuses only a default-named player over an odd colour: the original's strcpy from g_colors' run-time
            // neighbours (not called: a NULL there faults).
            if (colour >= 0 && colour <= 7 && colourLength > 20) {
                ++longRefused;
                continue;
            }
            ++oddRefused;
            if (colour >= 0 && colour <= 7) {
                ++bad;
                test::Fail(__FILE__, __LINE__, "getName refused colour " + Str(colour));
            }
            continue;
        }
        const char* i = ref::CallThis<const char*>(a::kGetName, static_cast<void*>(pd));
        ++runs;
        if (colourLength) ++longCompared;
        if (o != i || std::memcmp(pd + a::kName, ps.name.data(), ps.name.size())) {
            ++bad;
            test::Fail(__FILE__, __LINE__, "getName it " + Str(it) + " '" + name + "' human " + Str(human) + ": '" +
                                               i + "'/'" + o + "'");
        }
    }
    *generalText = savedText;
    std::memcpy(colours, savedColours.data(), 32);
    std::printf("  getName %d (GF-GAME-11: %d colours outside 0..7, %d of them renamed: refused)\n", runs, oddColours,
                oddRefused);
    std::printf("  long colour names: %d compared, %d renamed past m_name[21]: refused\n", longCompared, longRefused);
    NEED_AT_LEAST("odd_colour_names_compared", oddColours - oddRefused, 20);
    NEED_AT_LEAST("long_colour_names_refused", longRefused, 5);
}

namespace {
namespace tn {
constexpr ref::Addr kNextHuman = {0x4f5230, 0};  // fastcall getNextHumanPlayer(start) -> int
constexpr ref::Addr kTeamNames = {0x4f1af0, 0};  // fastcall getTeamNames(player, char* names) -> u8
constexpr ref::Addr kMain = {0x699538, 0};       // game* g_game
constexpr ref::Addr kGetPlayerName = {0x4ce820, 0};  // thiscall game::getPlayerName(gamePos) -> char*
constexpr uint32_t kTeams = 0x1f86c + 0x0d, kDead = 0x1f636;
}  // namespace tn
}  // namespace

// getNextHumanPlayer GOG 0x4f4ba0 and getTeamNames GOG 0x4f1460 (h3/game/victory NextHumanPlayer, TeamNames) against
// the image's on random seats: the human bytes (0, 1, odd values), the dead flags, the team bytes (one team, pairs,
// three and more players on a team, odd values), starts from -1 (refused: the original reads before the dead flags)
// past 8, players outside 0..7; the names and the renamed player records compared.
TEST(Diff_TeamNamesNextHuman) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    uint8_t* g = h3mtest::NewGame();
    uint32_t* main = h3mtest::At<uint32_t>(tn::kMain);
    const uint32_t savedMain = *main;
    *main = uint32_t(uintptr_t(g));
    // The texts getPlayerName reads (as Diff_PlayerName sets them up).
    const std::string computer = "Computer";
    uint8_t* text = New(0x40);
    char** lines = reinterpret_cast<char**>(New(sizeof(char*) * (a::kDefaultPlayerName + 1)));
    char* computerText = reinterpret_cast<char*>(New(computer.size() + 1));
    std::memcpy(computerText, computer.c_str(), computer.size());
    lines[a::kDefaultPlayerName] = computerText;
    std::memcpy(text + 0x20, &lines, 4);
    uint32_t* generalText = reinterpret_cast<uint32_t*>(uint32_t(a::kGeneralText));
    uint32_t* colours = reinterpret_cast<uint32_t*>(uint32_t(a::kColours));
    const uint32_t savedText = *generalText;
    std::array<uint32_t, 8> savedColours;
    std::memcpy(savedColours.data(), colours, 32);
    static const char* const kColourNames[8] = {"red", "blue", "tan", "green", "orange", "purple", "teal", "pink"};
    for (int i = 0; i < 8; ++i) {
        char* c = reinterpret_cast<char*>(New(16));
        std::strcpy(c, kColourNames[i]);
        colours[i] = uint32_t(uintptr_t(c));
    }
    *generalText = uint32_t(uintptr_t(text));
    h3::game::VictoryContext c;
    std::vector<std::string> general(size_t(a::kDefaultPlayerName) + 1);
    general[size_t(a::kDefaultPlayerName)] = computer;
    c.general = &general;
    c.emptyPlayerName = "Player";
    for (int i = 0; i < 8; ++i) c.playerColors[size_t(i)] = kColourNames[i];
    static const char* const kNames[] = {"Computer", "Player", "Ann", "zed", "", "PLAYER", "Bob"};
    std::mt19937 r(4242);
    int nextRuns = 0, nextRefused = 0, teamRuns = 0, bad = 0, minusOne = 0, singles = 0, pairs = 0, more = 0, nameRuns = 0,
        oddNames = 0;
    for (int it = 0; it < test::Cases(20000) && bad < 5; ++it) {
        h3::play::GameState st;
        h3::map::NewMapGame& ours = st.game;
        const int teams = int(r() % 4);  // 0: every player its own team
        for (int p = 0; p < 8; ++p) {
            const uint8_t human = r() % 2 ? uint8_t(r() % 4 == 0 ? r() : 1) : 0;
            const uint8_t dead = r() % 4 == 0 ? uint8_t(r() % 3 ? 1 : r()) : 0;
            const uint8_t team = teams == 0 ? uint8_t(p) : r() % 16 == 0 ? uint8_t(r()) : uint8_t(r() % unsigned(teams));
            h3::map::PlayerState& ps = ours.players[size_t(p)];
            ps.human = human;
            ps.owner = int8_t(p);
            ps.name.fill(0);
            const char* name = kNames[r() % std::size(kNames)];
            std::memcpy(ps.name.data(), name, std::strlen(name));
            ours.isDead[size_t(p)] = dead;
            ours.map.header.SetU8(0x0d + size_t(p), team);
            uint8_t* pd = g + a::kPlayers + a::kPlayerSize * uint32_t(p);
            std::memset(pd, 0, a::kPlayerSize);
            pd[0] = uint8_t(p);
            pd[a::kHuman] = human;
            std::memcpy(pd + a::kName, ps.name.data(), ps.name.size());
            g[tn::kDead + uint32_t(p)] = dead;
            g[tn::kTeams + uint32_t(p)] = team;
        }
        // getNextHumanPlayer.
        static const int kStarts[] = {-9, -8, -1, 0, 1, 6, 7, 8, 9, 15, 16, 0x7fffffff};
        const int start = r() % 2 ? int(r() % 8) : kStarts[r() % std::size(kStarts)];
        const std::optional<int32_t> o = h3::game::NextHumanPlayer(ours, start);
        if (!o) {
            ++nextRefused;
        } else {
            ++nextRuns;
            minusOne += *o == -1;
            const int i = ref::CallFast<int>(tn::kNextHuman, start);
            if (i != *o) {
                ++bad;
                test::Fail(__FILE__, __LINE__, "getNextHumanPlayer it " + Str(it) + " start " + Str(start) + ": " +
                                                   Str(i) + "/" + Str(*o));
            }
        }
        // getTeamNames.
        static const int kPlayers[] = {-1, 8, 100};
        const int player = r() % 8 ? int(r() % 8) : kPlayers[r() % std::size(kPlayers)];
        std::string names;
        const bool many = h3::game::TeamNames(ours, player, c, names);
        char buffer[512] = {};
        const uint8_t im = ref::CallFast<uint8_t>(tn::kTeamNames, player, static_cast<char*>(buffer));
        ++teamRuns;
        if (!many) ++singles;
        else if (names.find(", ") == std::string::npos) ++pairs;
        else ++more;
        bool same = (im != 0) == many && names == buffer;
        for (int p = 0; p < 8 && same; ++p)
            same = std::memcmp(g + a::kPlayers + a::kPlayerSize * uint32_t(p) + a::kName,
                               ours.players[size_t(p)].name.data(), ours.players[size_t(p)].name.size()) == 0;
        if (!same) {
            ++bad;
            test::Fail(__FILE__, __LINE__, "getTeamNames it " + Str(it) + " player " + Str(player) + ": " + Str(im) +
                                               " '" + buffer + "' / " + Str(many) + " '" + names + "'");
        }
        // game::getPlayerName with any position (its guard reads player 0 outside 0..7).
        static const int32_t kOdd[] = {INT32_MIN, -128, -9, -1, 8, 9, 100, 127, 255, INT32_MAX};
        const int32_t pos = r() % 2 ? int32_t(r() % 8) : kOdd[r() % std::size(kOdd)];
        const std::string on = h3::game::GetPlayerName(ours, pos, c);
        const char* in = ref::CallThis<const char*>(tn::kGetPlayerName, static_cast<void*>(g), pos);
        ++nameRuns;
        oddNames += pos < 0 || pos > 7;
        same = on == in;
        for (int p = 0; p < 8 && same; ++p)
            same = std::memcmp(g + a::kPlayers + a::kPlayerSize * uint32_t(p) + a::kName,
                               ours.players[size_t(p)].name.data(), ours.players[size_t(p)].name.size()) == 0;
        if (!same) {
            ++bad;
            test::Fail(__FILE__, __LINE__, "getPlayerName it " + Str(it) + " position " + Str(pos) + ": '" + in +
                                               "' / '" + on + "'");
        }
    }
    *generalText = savedText;
    std::memcpy(colours, savedColours.data(), 32);
    *main = savedMain;
    std::printf("  getNextHumanPlayer %d (-1 x%d; refused %d: a negative start), getTeamNames %d (one name %d, two "
                "%d, more %d), getPlayerName %d (%d outside 0..7)\n", nextRuns, minusOne, nextRefused, teamRuns, singles,
                pairs, more, nameRuns, oddNames);
    CHECK(minusOne > 0);
    CHECK(more > 0);
    CHECK(pairs > 0);
    CHECK(oddNames > 0);
}

#include "app/replay/states.h"

#include <algorithm>
#include <cstring>

#include "h3/save/save_game.h"
#include "h3/save/save_read.h"
#include "h3/save/sodsp_save.h"

namespace app::replay {

namespace {

using namespace h3::save;

constexpr uint32_t kPointBits = 0x3fff03ffu;  // of a packed place: x, y, z; the others are what the memory held
constexpr size_t kPuzzleGuess = 0x39;         // playerData::m_puzzleGuess
constexpr size_t kNamed = 6;                  // so many heroes and towns by their numbers

class Written : public SaveFile {
public:
    Bytes data;
    int32_t Write(const void* p, int32_t len) override {
        if (p && len > 0) data.insert(data.end(), static_cast<const uint8_t*>(p), static_cast<const uint8_t*>(p) + len);
        return len;
    }
};

bool Read(const Bytes& d, SaveGameState& s) {
    size_t used = 0;
    std::string why;
    if (ReadSavedGame(d.data(), d.size(), SaveDialect::Plain, s, &used, &why) == 0) return true;
    s = SaveGameState{};
    return ReadSavedGame(d.data(), d.size(), SaveDialect::HdSodSp, s, &used, &why) == 0;
}

void OnlyTheGame(SaveGameState& s) {
    DropNoState(s);
    s.saveName.clear();
    s.nameBuffer = {};
    s.headerStack = {};
    s.records.clear();
    s.sodSpCounts = false;
    s.hdTail.clear();
    for (h3::game::HeroState& h : s.heroes) {
        h.mixedPosition &= kPointBits;
        if (h.destX == -1) h.destZ = 0;
    }
    for (PlayerRecord& p : s.players) {
        uint32_t v;
        std::memcpy(&v, p.raw.data() + kPuzzleGuess, sizeof v);
        v &= kPointBits;
        std::memcpy(p.raw.data() + kPuzzleGuess, &v, sizeof v);
    }
    // The buffers of empty lists: the allocation's history.
    SaveExtras& x = s.extras;
    x.blackMarketsBuffer = x.whirlpoolsBuffer = x.gatePositionsBuffer = x.gateExitsBuffer = x.universitiesBuffer = false;
    x.monolithsTwoWayBuffer = {};
    x.monolithsOneWayBuffer = {};
    for (CreatureBank& b : s.creatureBanks) b.hasBuffer = false;
}

template <class T, class Write>
void Compare(const char* what, const T& a, T& b, const Write& write, std::vector<std::string>& out) {
    std::string which;
    size_t n = 0;
    for (size_t i = 0; i < std::min(a.size(), b.size()); ++i) {
        Written x, y;
        write(x, a[i]), write(y, b[i]);
        if (x.data != y.data && n++ < kNamed) which += " " + std::to_string(i);
    }
    if (n || a.size() != b.size()) out.push_back(what + which + (n > kNamed ? " and " + std::to_string(n - kNamed) + " more" : ""));
    b = a;
}

}  // namespace

std::string StatesDiffer(const Bytes& a, const Bytes& b) {
    SaveGameState x, y;
    if (!Read(a, x) || !Read(b, y)) return "not readable";
    OnlyTheGame(x), OnlyTheGame(y);
    std::vector<std::string> parts;
    Compare("player", x.players, y.players, [](SaveFile& f, const PlayerRecord& p) { SavePlayer(f, p); }, parts);
    Compare("town", x.towns, y.towns, [](SaveFile& f, const h3::game::TownState& t) { SaveTown(f, t); }, parts);
    Compare("hero", x.heroes, y.heroes, [](SaveFile& f, const h3::game::HeroState& h) { SaveHero(f, h); }, parts);
    const auto cell = [](SaveFile& f, const h3::map::MapCell& c) {
        const int32_t values[] = {int32_t(c.setup), int32_t(c.flags), int32_t(c.objectType), int32_t(c.objectSubtype), int32_t(c.drawnObject), int32_t(c.draws.size())};
        f.Write(values, sizeof values);
    };
    Compare("cell", x.map.body.cells, y.map.body.cells, cell, parts);
    if (x.map.body.tileVision != y.map.body.tileVision) parts.push_back("what is explored");
    y.map.body.tileVision = x.map.body.tileVision;
    if (x.currentPlayer != y.currentPlayer) parts.push_back("the current player");
    y.currentPlayer = x.currentPlayer;
    Written u, v;
    SaveGameData(x, u), SaveGameData(y, v);
    if (u.data != v.data) {
        const size_t n = std::min(u.data.size(), v.data.size());
        size_t at = 0;
        while (at < n && u.data[at] == v.data[at]) ++at;
        parts.push_back("the rest at byte " + std::to_string(at) + " of " + std::to_string(n));
    }
    std::string text;
    for (const std::string& p : parts) text += (text.empty() ? "" : ", ") + p;
    return text;
}

}  // namespace app::replay

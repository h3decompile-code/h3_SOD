#pragma once
// Small pictures of the viewer's panel: the game's own, made as large as a row wants them, and the signs of its buttons.
#include <cstdint>
#include <map>
#include <string>
#include <tuple>
#include <vector>

#include "app/replay/entries.h"
#include "h3/ui/bitmap16.h"

namespace app {
class App;
}

namespace app::replay {

struct Picture {
    int w = 0, h = 0;
    std::vector<uint32_t> pixels;  // 0xAARRGGBB, the colour multiplied by the alpha
    void Draw(h3::ui::Bitmap16& to, int x, int y) const;
    void DrawIn(h3::ui::Bitmap16& to, int x, int y, int width, int height) const {  // in the middle
        Draw(to, x + (width - w) / 2, y + (height - h) / 2);
    }
};

// The signs drawn here: lines and triangles.
enum class Sign {
    kPlay,
    kPause,
    kBack,
    kNext,
    kStart,
    kEnd,
    kRoundBack,
    kRoundNext,
    kClose,
    kFold,
    kUnfold,
    kSettings,
    kEnter,
    kExit,
    kComment,
    kLess,
    kMore,
    kMap,
    kPlayOn,
    kSwap,
    kFlag,
    kPencil,
    kQuestion,
    kFollow,
    kSummary,
    kSwords,
    kEvent,
    kLeft,
    kRight,
    kUp,
    kDown,
    kApart,     // one stack in two
    kTogether,  // two in one
    kChange,
    kScales,
    kArrowUp,
    kArrowDown,
    kUpgrade,  // two angles, one over the other
    kTroops,   // a head and its shoulders
    kArtifacts  // a crown
};

class Pictures {
public:
    explicit Pictures(App& app) : app_(app) {}
    // A frame of a DEF, a PCX: scaled down to fit w x h, its empty edges cut off when `trim`.
    const Picture& Def(const char* name, int frame, int w, int h, bool trim = false);
    // An object of the map, whole and without its shadow.
    const Picture& Object(const std::string& def, int w, int h);
    const Picture& Pcx(const std::string& name, int w, int h);
    const Picture& Of(Sign s, int size, uint32_t rgb);
    const Picture& Hero(int hero, int w, int h);
    const Picture& Creature(int type, int w, int h);
    // The sign of what a player does outside the battles.
    const Picture& Deed(const Entry& e, int size);

private:
    App& app_;
    std::map<std::tuple<std::string, int, int, int>, Picture> all_;
};

}  // namespace app::replay

#pragma once
// The adventure map view's stand (GOG only): after newMap has made the same game on both sides (nmtest::MapRun), the
// image's advManager stand-in (the newMap stand's buffer at g_advManager) gets the view's DEFs, fields and a fake
// adventure window; g_windowManager is a stand-in whose screen bitmap is a memory buffer; the outside world is trapped
// (pollSound, the Windows pump, heroWindowManager::updateScreen records its rectangle, the chat line and the bottom
// view do nothing). The port's AdvMapWorld gets the same state. The caller sets the per-case fields on both sides.
#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <vector>

#include "difftest/newmap_stand.h"
#include "difftest/ui_stand.h"
#include "h3/ui/advmap/adv_view.h"

namespace advstand {

namespace g {  // GOG addresses
constexpr uint32_t kCompleteDraw = 0x40f3f0, kUpdateRadar = 0x412c40, kAdvUpdateScreen = 0x40f270;
constexpr uint32_t kWindowManager = 0x699280, kSystemPalette = 0x6aacb0, kCloudType = 0x65f694;
constexpr uint32_t kCompleteDrawEnabled = 0x6989c0, kAllCells = 0x699538, kPuzzle = 0x6989f4, kHideCursor = 0x6983f8;
constexpr uint32_t kRemoteOn = 0x69954c, kVisibilityBit = 0x69ccbc, kCurrentPlayer = 0x69ccb0;
constexpr uint32_t kLocalGamePos = 0x699554, kNetProtocol = 0x6989f0, kNewWalkSample = 0x6968e4;
constexpr uint32_t kInViewWorld = 0x6aac3c, kGoSolo = 0x691209, kViewScale = 0x68c6b8, kTimers = 0x698998;
constexpr uint32_t kMapWidth = 0x6783c8, kMapHeight = 0x6783cc;
constexpr uint32_t kPollSound = 0x4ed490, kProcessMessage = 0x4f7fb0, kWmUpdateScreen = 0x602bd0;
constexpr uint32_t kChatUpdate = 0x553d00, kDrawChatText = 0x403f20, kUpdBottomView = 0x415de0;
constexpr uint32_t kTimeGetTimeImport = 0x63a354;
}  // namespace g

// A global of the image saved and restored.
class SavedGlobal {
public:
    SavedGlobal(uint32_t at, size_t size);
    ~SavedGlobal();
    SavedGlobal(const SavedGlobal&) = delete;
    SavedGlobal& operator=(const SavedGlobal&) = delete;

private:
    uint8_t* p_;
    std::vector<uint8_t> saved_;
};

struct Rect {
    int x, y, w, h;
    bool operator==(const Rect& o) const { return x == o.x && y == o.y && w == o.w && h == o.h; }
};

// The stand: the DEFs of both sides (loaded once), the image's traps and globals while it lives.
class Stand {
public:
    explicit Stand(nmtest::Stand& s);
    ~Stand();
    Stand(const Stand&) = delete;
    Stand& operator=(const Stand&) = delete;
    bool Ok() const { return ok_; }

    // After a MapRun: the map's size and the game into both sides' state.
    void BindMap(h3::map::NewMapGame& game);
    // The view's fields into the image's advManager (the port's view is the reference).
    void WriteView(const h3::ui::advmap::AdvMapView& v);
    // The image's view fields that drawing changes, read back.
    void ReadView(h3::ui::advmap::AdvMapView& v) const;
    // The globals both sides read (from the port's world).
    void WriteWorld(const h3::ui::advmap::AdvMapWorld& w);
    // Fills both screens and the system palettes with the same random content.
    void Reset(uint32_t seed);

    nmtest::Stand& s;
    h3::ui::advmap::AdvMapSprites sprites;
    h3::ui::advmap::AdvMapWorld world;
    std::vector<uint16_t> myScreen, refScreen, initial;
    std::unique_ptr<h3::ui::Bitmap16> myBitmap;
    uistand::RefBitmap refBitmap;
    alignas(4) uint8_t refWm[0x80] = {};
    alignas(4) uint8_t refAdvWindow[0x100] = {};
    alignas(4) uint8_t refRadarWidget[0x40] = {};
    alignas(4) uint8_t refPalette[0x220] = {};
    h3::res::Palette16 palette{};
    std::array<uint8_t, 256> cloudType{};
    std::vector<uint16_t> route;
    std::vector<Rect> myUpdates;
    static std::vector<Rect> refUpdates;

private:
    bool ok_ = false;
    std::vector<h3::res::Def*> myDefs_;
    std::vector<void*> refDefs_;
    std::vector<std::unique_ptr<uistand::BytePatch>> patches_;
    std::vector<std::unique_ptr<SavedGlobal>> saved_;
};

// A hero of the map put into a boat of the map on both sides for one case (the boat arms of the hero drawing: froth,
// flag and boat by the boat's type and owner): a boat of the map made active and occupied by the hero with a type 0..2
// and an owner 0..7, and the hero's boat flag (bit 18). One case in `oneIn` when the map has boats and heroes. The
// destructor puts everything back on both sides.
class BoatHero {
public:
    BoatHero(h3::map::NewMapGame& game, uint8_t* g, const std::vector<int32_t>& heroes, std::mt19937& r, int oneIn = 3);
    ~BoatHero();
    BoatHero(const BoatHero&) = delete;
    BoatHero& operator=(const BoatHero&) = delete;
    bool On() const { return saved_.has_value(); }
    int32_t Hero() const { return saved_ ? saved_->hero : -1; }

private:
    struct Saved {
        size_t index = 0;
        h3::map::Boat ours;
        uint8_t image[0x28] = {};
        int32_t hero = -1;
        uint32_t flags = 0, imageFlags = 0;
    };
    h3::map::NewMapGame& game_;
    uint8_t* g_;
    std::optional<Saved> saved_;
};

}  // namespace advstand

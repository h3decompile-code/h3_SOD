#include "difftest/advmap_stand.h"

#include <windows.h>

#include <cstddef>
#include <cstring>
#include <random>

#include "difftest/ref_image.h"
#include "difftest/screen_stand.h"
#include "h3/mod/options.h"
#include "h3/mod/sodsp_state.h"

namespace advstand {

using namespace h3::ui::advmap;

std::vector<Rect> Stand::refUpdates;
std::function<void()> Stand::refShown;

namespace {

template <class T>
T& At(uint32_t a) {
    return *reinterpret_cast<T*>(static_cast<uintptr_t>(a));
}

void Put32(uint8_t* p, uint32_t v) { std::memcpy(p, &v, 4); }
void Put16(uint8_t* p, uint16_t v) { std::memcpy(p, &v, 2); }
uint32_t Get32(const uint8_t* p) {
    uint32_t v;
    std::memcpy(&v, p, 4);
    return v;
}

// heroWindowManager::updateScreen(x, y, w, h): thiscall, recorded.
void __fastcall RecUpdateScreen(void*, void*, int x, int y, int w, int h) {
    Stand::refUpdates.push_back({x, y, w, h});
    if (Stand::refShown) Stand::refShown();
}

uint32_t PackPoint(Point p) {
    return (uint32_t(uint16_t(p.x)) & 0x3ff) | ((uint32_t(uint16_t(p.y)) & 0x3ff) << 16) |
           ((uint32_t(uint16_t(p.z)) & 0xf) << 26);
}

uint32_t Ptr(const void* p) { return uint32_t(uintptr_t(p)); }

}  // namespace

SavedGlobal::SavedGlobal(uint32_t at, size_t size) : p_(reinterpret_cast<uint8_t*>(uintptr_t(at))), saved_(p_, p_ + size) {}
SavedGlobal::~SavedGlobal() { std::memcpy(p_, saved_.data(), saved_.size()); }

std::string ScreenDifference(const std::vector<uint16_t>& ours, const std::vector<uint16_t>& image) {
    const uistand::Differing d = uistand::DifferentPixels(ours, image);
    if (!d.count) return "";
    const uistand::Surface& sf = uistand::g_surface;
    // H3_MAP_DUMP=<folder>/: the two screens of the first differences, raw.
    static int dumped = 0;
    if (const char* folder = std::getenv("H3_MAP_DUMP"); folder && dumped < 8) {
        const std::vector<uint16_t>* screens[2] = {&ours, &image};
        for (int k = 0; k < 2; ++k)
            if (FILE* f = std::fopen((std::string(folder) + std::to_string(dumped) + (k ? "_hd.raw" : "_our.raw")).c_str(), "wb")) {
                std::fwrite(screens[k]->data(), 2, screens[k]->size(), f);
                std::fclose(f);
            }
        ++dumped;
    }
    std::string first;
    for (int y = d.t; y <= d.b && first.empty(); ++y)
        for (int x = d.l; x <= d.r && first.empty(); ++x) {
            const size_t at = (size_t(y) * size_t(sf.w) + size_t(x)) * (sf.deep ? 2 : 1);
            const uint32_t a = sf.deep ? ours[at] | uint32_t(ours[at + 1] & 0xff) << 16 : ours[at];
            const uint32_t b = sf.deep ? image[at] | uint32_t(image[at + 1] & 0xff) << 16 : image[at];
            char t[100];
            if (a != b) std::snprintf(t, sizeof t, "(%d, %d) ours %x image %x", x, y, a, b), first = t;
        }
    return "pixel " + first + ", " + std::to_string(d.count) + " differ in (" + std::to_string(d.l) + ", " +
           std::to_string(d.t) + ")-(" + std::to_string(d.r) + ", " + std::to_string(d.b) + ")";
}

void WritePalette(uint8_t* image, const h3::res::Palette16& p) {
    constexpr int kColours = 0x1c, kWideTable = 0x218;
    std::memcpy(image + kColours, p.data(), 0x200);
    if (!uistand::g_surface.deep) return;
    const void* wide = p.deep.data();
    std::memcpy(image + kWideTable, &wide, 4);
}

Stand::Stand(nmtest::Stand& st)
    : s(st), myScreen(uistand::g_surface.Words()), refScreen(uistand::g_surface.Words()), savedLayout_(h3::ui::Layout()) {
    if (ref::CurrentBuild() == ref::Build::Rus || !s.ok) return;
    uistand::PrepareImageDecoders();
    const uistand::Surface& sf = uistand::g_surface;
    if (sf.picture) {
        h3::ui::SetLayout(sf.w, sf.h);
        h3::ui::SetHdLayout(true);
        h3::ui::Bitmap16::deep = sf.deep;
        if (scrstand::Screens::made) hdFiles = scrstand::Screens::made(s.st.rc);
        {  // (a test may build the stand while the options are the original's: hdpicture::HdDraws(false))
            const h3::mod::Options options = h3::mod::Current();
            h3::mod::Current().hd.commonFiles = true;
            hdPictures = h3::ui::HdPictures::Make(s.st.rc, h3::ui::Layout());
            h3::mod::Current() = options;
        }
        world.layout = h3::ui::Layout();
        world.hd = hdPictures.get();
        if (const h3::res::Palette565Resource* p = h3::res::LoadPalette565(s.st.rc, "game.pal")) palette = p->colors;
    }
    const h3::res::PixelFormat fmt = h3::res::PixelFormat::Rgb565();
    h3::ui::Bitmap16::masks = {fmt.rMask, fmt.gMask, fmt.bMask};

    // Both sides' DEFs in advManager::open's order (the image through its own resource manager).
    bool all = true;
    for (const AdvMapSpriteName& n : AdvMapSpriteNames(sprites)) {
        h3::res::Def* d = h3::res::LoadDef(s.st.rc, n.name);
        *n.slot = d;
        myDefs_.push_back(d);
        void* r = ref::CallFast<void*>(uint32_t(ref::Addr{0x55c9c0, 0}), n.name);
        refDefs_.push_back(r);
        if (!d || !r) all = false;
    }
    if (!all) return;

    myBitmap = std::make_unique<h3::ui::Bitmap16>(0, 0);
    myBitmap->ReferenceBytes(sf.w, sf.h, sf.Pitch(), reinterpret_cast<uint8_t*>(myScreen.data()), sf.deep);
    refBitmap.Set(sf.w, sf.h, sf.Pitch(), refScreen.data());
    Put32(refWm + 0x40, Ptr(refBitmap.raw));
    Put32(refWm + 0x34, 1);

    const std::vector<std::pair<uint32_t, size_t>> globals = {
        {g::kWindowManager, 4}, {g::kSystemPalette, 4}, {g::kCompleteDrawEnabled, 4}, {g::kAllCells, 4},
        {g::kPuzzle, 4},        {g::kHideCursor, 4},    {g::kRemoteOn, 4},            {g::kVisibilityBit, 1},
        {g::kCurrentPlayer, 4}, {g::kLocalGamePos, 4},  {g::kNetProtocol, 4},         {g::kNewWalkSample, 4},
        {g::kInViewWorld, 4},   {g::kGoSolo, 1},        {g::kViewScale, 4},           {g::kTimers, 40},
        {g::kMapWidth, 4},      {g::kMapHeight, 4}};
    for (const auto& [a, n] : globals) saved_.push_back(std::make_unique<SavedGlobal>(a, n));
    Arm();
    At<uint32_t>(g::kWindowManager) = Ptr(refWm);
    At<uint32_t>(g::kSystemPalette) = Ptr(refPalette);
    At<int32_t>(g::kNetProtocol) = 0;
    At<uint32_t>(g::kNewWalkSample) = 0;

    // The fake adventure window: the radar widget at its place in the frame (630, 26, 144 x 144; on a wider
    // screen at the right edge), any chat widget.
    const int radarX = 630 + world.layout.dx;
    Put32(refAdvWindow + 0x4c, Ptr(refRadarWidget));
    Put32(refAdvWindow + 0x54, Ptr(refRadarWidget));
    Put16(refRadarWidget + 0x18, uint16_t(radarX));
    Put16(refRadarWidget + 0x1a, 26);
    Put16(refRadarWidget + 0x1c, 144);
    Put16(refRadarWidget + 0x1e, 144);
    world.radarRect = {radarX, 26, 144, 144};

    std::memcpy(cloudType.data(), reinterpret_cast<const void*>(uintptr_t(g::kCloudType)), 256);
    world.sprites = &sprites;
    world.eventPicture = g_eventPicture;
    world.screen = myBitmap.get();
    world.blend = h3::res::BlendMasks::FromFormat(fmt);
    world.systemPalette = &palette;
    world.cloudType = cloudType.data();
    world.res = &s.st.rc;
    world.updateScreen = [this](int x, int y, int w, int h) { myUpdates.push_back({x, y, w, h}); };
    ok_ = true;
}

// The image's traps: the outside world.
void Stand::Arm() {
    patches_.push_back(std::make_unique<uistand::BytePatch>(g::kPollSound, std::vector<uint8_t>{0xC3}));
    patches_.push_back(std::make_unique<uistand::BytePatch>(g::kProcessMessage, std::vector<uint8_t>{0xC3}));
    patches_.push_back(std::make_unique<uistand::BytePatch>(
        g::kWmUpdateScreen, uistand::Jump(g::kWmUpdateScreen, reinterpret_cast<const void*>(&RecUpdateScreen))));
    patches_.push_back(std::make_unique<uistand::BytePatch>(g::kChatUpdate, std::vector<uint8_t>{0xC2, 0x0C, 0x00}));
    patches_.push_back(std::make_unique<uistand::BytePatch>(g::kDrawChatText, std::vector<uint8_t>{0xC2, 0x04, 0x00}));
    patches_.push_back(std::make_unique<uistand::BytePatch>(g::kUpdBottomView, std::vector<uint8_t>{0xC2, 0x0C, 0x00}));
    {
        const uint32_t clock = Ptr(reinterpret_cast<const void*>(&uistand::ClockTime));
        std::vector<uint8_t> slot(4);
        std::memcpy(slot.data(), &clock, 4);
        patches_.push_back(std::make_unique<uistand::BytePatch>(g::kTimeGetTimeImport, slot));
    }
}

void Stand::SetRadarSide(int side) {
    Put16(refRadarWidget + 0x1c, uint16_t(side));
    Put16(refRadarWidget + 0x1e, uint16_t(side));
}

Stand::~Stand() {
    patches_.clear();
    saved_.clear();
    for (h3::res::Def* d : myDefs_)
        if (d) s.st.cache.Release(d);
    for (void* r : refDefs_)
        if (r) ref::CallThis<void>((*reinterpret_cast<uint32_t* const*>(r))[1], r);
    hdPictures.reset();
    hdFiles.reset();
    if (uistand::g_surface.picture && ok_) {
        h3::ui::SetLayout(savedLayout_.w, savedLayout_.h);
        h3::ui::SetHdLayout(savedLayout_.hd);
    }
}

void Stand::BindMap(h3::map::NewMapGame& game) {
    if (g_eventPicture) h3::mod::SodSpSessionState().findMe = g_findMe;
    world.game = &game;
    world.mapWidth = world.mapHeight = game.map.map.body.size;
    uint8_t* adv = s.adv.data();
    Put32(adv + 0x44, Ptr(refAdvWindow));
    const std::vector<AdvMapSpriteName> names = AdvMapSpriteNames(sprites);
    for (size_t i = 0; i < names.size(); ++i) {
        const uintptr_t off = uintptr_t(names[i].slot) - uintptr_t(&sprites);
        uint32_t at = 0;
        // AdvMapSprites mirrors advManager +0x60..+0x1ec slot for slot, except movingObject (+0xe0).
        if (names[i].slot == &sprites.movingObject)
            at = 0xe0;
        else if (off < offsetof(AdvMapSprites, movingObject))
            at = 0x60 + uint32_t(off / sizeof(void*)) * 4;
        else
            at = 0x10c + uint32_t((off - offsetof(AdvMapSprites, heroes)) / sizeof(void*)) * 4;
        Put32(adv + at, Ptr(refDefs_[i]));
    }
}

void Stand::WriteView(const AdvMapView& v) {
    uint8_t* adv = s.adv.data();
    adv[0x3c] = v.debugShowFps;
    Put32(adv + 0x48, Ptr(v.routeArray));
    Put32(adv + 0x4c, uint32_t(v.showRoute));
    Put32(adv + 0xe4, PackPoint(v.radarOrigin));
    Put32(adv + 0xf4, uint32_t(v.scrollX));
    Put32(adv + 0xf8, uint32_t(v.scrollY));
    Put32(adv + 0x100, uint32_t(v.animCtr));
    adv[0x104] = v.animCtrPaused;
    adv[0x1ec] = v.drawCursor;
    Put32(adv + 0x1fc, uint32_t(v.cursorSequence));
    Put32(adv + 0x200, uint32_t(v.cursorFrameCount));
    Put32(adv + 0x208, uint32_t(v.cursorDrawn));
    Put32(adv + 0x218, uint32_t(v.movingObjectIndex));
    Put32(adv + 0x21c, uint32_t(v.movingObjectSequence));
    Put32(adv + 0x220, uint32_t(v.movingObjectFrame));
    Put32(adv + 0x38c, uint32_t(v.heroLogoShowing));
    adv[0x390] = v.heroMoving;
}

void Stand::ReadView(AdvMapView& v) const {
    const uint8_t* adv = s.adv.data();
    v.animCtr = int32_t(Get32(adv + 0x100));
    v.drawCursor = adv[0x1ec];
    v.cursorFrameCount = int32_t(Get32(adv + 0x200));
    v.cursorDrawn = int32_t(Get32(adv + 0x208));
    v.heroLogoShowing = int32_t(Get32(adv + 0x38c));
}

void Stand::WriteWorld(const AdvMapWorld& w) {
    At<int32_t>(g::kCompleteDrawEnabled) = w.completeDrawEnabled;
    At<int32_t>(g::kAllCells) = w.completeDrawAllCells;
    At<int32_t>(g::kPuzzle) = w.drawingPuzzle;
    At<int32_t>(g::kHideCursor) = w.specialHideCursor;
    At<int32_t>(g::kRemoteOn) = w.remoteOn;
    At<uint8_t>(g::kVisibilityBit) = w.visibilityBit;
    At<int32_t>(g::kLocalGamePos) = w.localPlayer;
    At<int32_t>(g::kInViewWorld) = w.inViewWorld;
    At<uint8_t>(g::kGoSolo) = w.goSolo ? 1 : 0;
    At<float>(g::kViewScale) = w.viewWorldScale;
    At<int32_t>(g::kMapWidth) = w.mapWidth;
    At<int32_t>(g::kMapHeight) = w.mapHeight;
}

void Stand::Reset(uint32_t seed) {
    std::mt19937 rng(seed);
    for (size_t i = 0; i < myScreen.size(); ++i) myScreen[i] = refScreen[i] = uint16_t(rng());
    initial = myScreen;
    if (!uistand::g_surface.picture)
        for (uint16_t& c : palette) c = uint16_t(rng());
    WritePalette(refPalette, palette);
    myUpdates.clear();
    refUpdates.clear();
}

BoatHero::BoatHero(h3::map::NewMapGame& game, uint8_t* g, const std::vector<int32_t>& heroes, std::mt19937& r, int oneIn)
    : game_(game), g_(g) {
    constexpr uint32_t kBoats = 0x4e3b8, kHeroFlags = 0x105, kInBoat = 0x40000;
    std::vector<h3::map::Boat>& boats = game.map.map.objects.boats;
    const uint32_t imageBoats = h3mtest::U32At(g + kBoats + 4);
    if (boats.empty() || heroes.empty() || !imageBoats || r() % uint32_t(oneIn) != 0) return;
    Saved b;
    b.index = r() % boats.size();
    b.hero = heroes[r() % heroes.size()];
    b.ours = boats[b.index];
    uint8_t* e = reinterpret_cast<uint8_t*>(uintptr_t(imageBoats)) + 0x28 * b.index;
    std::memcpy(b.image, e, 0x28);
    h3::game::HeroState& h = game.heroes[size_t(b.hero)];
    b.flags = h.flags;
    b.imageFlags = h3mtest::U32At(nmtest::HeroAt(g, b.hero) + kHeroFlags);
    h3::map::Boat& nb = boats[b.index];
    nb.active = 1;
    nb.unknown24 = 1;  // occupied
    nb.hero = b.hero;
    nb.subtype = uint8_t(r() % 3);
    nb.owner = uint8_t(r() % 8);
    e[0x18] = 1;
    e[0x24] = 1;
    nmtest::Put32(e + 0x20, uint32_t(b.hero));
    e[0x1a] = nb.subtype;
    e[0x1c] = nb.owner;
    h.flags |= kInBoat;
    nmtest::Put32(nmtest::HeroAt(g, b.hero) + kHeroFlags, b.imageFlags | kInBoat);
    saved_ = b;
}

BoatHero::~BoatHero() {
    if (!saved_) return;
    constexpr uint32_t kBoats = 0x4e3b8, kHeroFlags = 0x105;
    game_.map.map.objects.boats[saved_->index] = saved_->ours;
    uint8_t* e = reinterpret_cast<uint8_t*>(uintptr_t(h3mtest::U32At(g_ + kBoats + 4))) + 0x28 * saved_->index;
    std::memcpy(e, saved_->image, 0x28);
    game_.heroes[size_t(saved_->hero)].flags = saved_->flags;
    nmtest::Put32(nmtest::HeroAt(g_, saved_->hero) + kHeroFlags, saved_->imageFlags);
}

}  // namespace advstand

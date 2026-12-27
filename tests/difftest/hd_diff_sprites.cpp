// Block HD-C5: the sprites' frame guard (HD.Misc.Misc), the heroes in a boat, the fades (UI.DarkTransitions) and the
// system cursors (HD_SCX2.dll, Graphics.SystemCursors) of a running HD Mod against ours (re/notes/hd_mod.md "Block
// HD-C5"). The DEFs are ours, given to the image in its own layout; a stand copy at 16 bits (game_ui) draws them with
// the original's decoders, one at 32 bits (game_tc32) with HD.True32's.
#include <windows.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "app/system_cursor.h"
#include "difftest/call_trap.h"
#include "difftest/hd_stand.h"
#include "difftest/ref_image.h"
#include "difftest/ui_stand.h"
#include "h3/av/video.h"
#include "h3/map/newmap.h"
#include "h3/mod/options.h"
#include "h3/res/def.h"
#include "h3/res/lod.h"
#include "h3/ui/advmap/adv_cells.h"
#include "h3/ui/advmap/adv_view.h"
#include "h3/ui/advmap/mouse_manager.h"
#include "h3/ui/layout.h"
#include "h3/ui/sprite.h"
#include "h3/ui/window.h"
#include "test.h"

namespace {

using calltrap::Call;
using calltrap::Conv;
namespace res = h3::res;
namespace ui = h3::ui;

uint8_t* HdSod() { return reinterpret_cast<uint8_t*>(GetModuleHandleA("HD_SOD.dll")); }
uint8_t* HdScx() { return reinterpret_cast<uint8_t*>(GetModuleHandleA("HD_SCX2.dll")); }
template <class T>
T& At(uint32_t a) {
    return *reinterpret_cast<T*>(uintptr_t(a));
}
uint32_t U(const void* p) { return uint32_t(uintptr_t(p)); }
int32_t* HdVar(const char* name) {
    using Get = int32_t*(__thiscall*)(void*, const char*);
    return reinterpret_cast<Get>(HdSod() + 0x4b30)(*reinterpret_cast<void**>(HdSod() + 0x1167c4), name);
}

struct Keep {
    std::vector<std::pair<int32_t*, int32_t>> saved;
    void Set(int32_t* p, int32_t v) { saved.push_back({p, *p}), *p = v; }
    ~Keep() {
        for (auto it = saved.rbegin(); it != saved.rend(); ++it) *it->first = it->second;
    }
};
// The game's surfaces at the stand's depth.
struct Depth {
    bool saved = ui::Bitmap16::deep;
    explicit Depth(bool deep) { ui::Bitmap16::deep = deep; }
    ~Depth() { ui::Bitmap16::deep = saved; }
};

// HD.True32 at work in the image: its hook stands at Bitmap16Bit::Draw.
bool Deep() { return GetModuleHandleA("HD_TC2.dll") && At<uint8_t>(0x44df80) == 0xe9; }
std::vector<uint32_t> With(std::vector<uint32_t> a) {
    if (!Deep()) return a;
    std::ifstream f(std::string(H3_REPO_DIR) + "/re/patchmap/hd_injections.csv");
    for (std::string line; std::getline(f, line);)
        if (line.find(",HD.True32,text,") != std::string::npos) a.push_back(uint32_t(std::strtoul(line.c_str(), nullptr, 16)));
    return a;
}

int Between(std::mt19937& r, int lo, int hi) { return lo + int(r() % uint32_t(hi - lo + 1)); }

// A DEF of ours as the image's CSprite: the groups with `past` more frame pointers after their own ones (what the
// original reads for a number outside the group).
class ImageDef {
public:
    static constexpr int kPast = 3;
    explicit ImageDef(const res::Def& d) {
        std::memcpy(palette_ + 0x1c, d.pal16.data(), 0x200);
        if (Deep()) {
            std::memcpy(wide_.data(), d.pal16.deep.data(), sizeof wide_);
            const uint32_t w = U(wide_.data());
            std::memcpy(palette_ + 0x218, &w, 4);
        }
        for (const res::DefGroup& g : d.groups) {
            auto group = std::make_unique<Group>();
            for (const res::DefFrame* f : g.frames) group->frames.push_back(f ? U(Frame(*f)) : 0);
            const size_t own = group->frames.size();
            for (int i = 0; own && i < kPast; ++i) group->frames.push_back(group->frames[size_t(i) % own]);
            group->raw[0] = group->raw[1] = uint32_t(own);
            group->raw[2] = U(group->frames.data());
            table_.push_back(g.active ? U(group->raw) : 0);
            groups_.push_back(std::move(group));
        }
        Put(0x1c, U(table_.data())), Put(0x20, U(palette_)), Put(0x28, uint32_t(d.groups.size()));
        Put(0x30, d.width), Put(0x34, d.height);
    }
    ~ImageDef() {
        for (auto& f : frames_) ref::CallThis<void>(ref::Addr{0x47bd50, 0}, static_cast<void*>(f->raw));
    }
    ImageDef(const ImageDef&) = delete;
    ImageDef& operator=(const ImageDef&) = delete;
    void* p() { return raw_; }
    void Put(size_t at, uint32_t v) { std::memcpy(raw_ + at, &v, 4); }
    uint32_t Get(size_t at) const {
        uint32_t v;
        std::memcpy(&v, raw_ + at, 4);
        return v;
    }
    uint32_t* GroupRaw(int i) { return groups_[size_t(i)]->raw; }
    std::vector<uint32_t>& Table() { return table_; }

private:
    struct Group {
        uint32_t raw[3] = {};
        std::vector<uint32_t> frames;
    };
    struct FrameRaw {
        alignas(4) uint8_t raw[0x48] = {};
    };
    void* Frame(const res::DefFrame& f) {
        frames_.push_back(std::make_unique<FrameRaw>());
        void* const p = frames_.back()->raw;
        ref::CallThis<void*>(ref::Addr{0x47bc80, 0}, p, "frame", f.fullW, f.fullH, static_cast<const void*>(f.data.data()),
                             uint32_t(f.data.size()), f.comp, f.frameW, f.frameH, f.left, f.top);
        return p;
    }
    alignas(4) uint8_t raw_[0x40] = {};
    alignas(4) uint8_t palette_[0x21c] = {};
    std::array<uint32_t, 256> wide_{};
    std::vector<uint32_t> table_;
    std::vector<std::unique_ptr<Group>> groups_;
    std::vector<std::unique_ptr<FrameRaw>> frames_;
};

using DefPtr = std::unique_ptr<res::Def>;
DefPtr Load(res::LodArchive& lod, int entry) {
    std::vector<uint8_t> d;
    const std::string file = lod.Entries()[size_t(entry)].name;
    if (file.size() < 4 || _stricmp(file.c_str() + file.size() - 4, ".def") || !lod.Read(entry, d)) return nullptr;
    DefPtr def = res::ParseDef(d.data(), d.size(), file.c_str(), res::PixelFormat::Rgb565());
    if (!def || def->groups.empty()) return nullptr;
    for (const res::DefGroup& g : def->groups)
        for (const res::DefFrame* f : g.frames)
            if (!f || !res::ValidateDefFrame(*f) || f->fullW > 900 || f->fullH > 700) return nullptr;
    return def;
}
DefPtr Load(res::LodArchive& lod, const char* name) {
    for (int e = 0; e < int(lod.Entries().size()); ++e)
        if (!_stricmp(lod.Entries()[size_t(e)].name, name)) return Load(lod, e);
    return nullptr;
}

// The guarded functions (HD_SOD 0x010151f0, 0x01015000, 0x01015070, 0x010150f0, 0x01015170 over 0x01014b30).
enum Fn { kDraw, kCreature, kAdvObj, kFlag, kObjShadow, kPointer, kInterface, kTile, kShroud, kHero, kHeroShadow, kHeroAlpha, kSpell, kFns };
struct Guarded {
    const char* name;
    uint32_t at;
    bool group;     // takes the group's number (else group 0)
    int8_t format;  // the frames' format its decoder is for (2: whole tiles, 0, too); -1: any
};
constexpr Guarded kGuarded[kFns] = {
    {"Draw", 0x47b610, true, -1},           {"DrawCreature", 0x47b680, true, 1},   {"DrawAdvObj", 0x47b6e0, false, 3},
    {"DrawAdvObjWithFlag", 0x47b730, false, 3}, {"DrawAdvObjShadow", 0x47b780, false, 3}, {"DrawPointer", 0x47b7d0, false, -1},
    {"DrawInterface", 0x47b820, false, -1}, {"DrawTile", 0x47b870, false, 2},      {"DrawShroudTile", 0x47b910, false, 2},
    {"DrawHero", 0x47b9a0, true, 3},        {"DrawHeroShadow", 0x47b9f0, true, 3}, {"DrawHeroAlpha", 0x47ba40, true, 3},
    {"DrawSpellEffect", 0x47ba90, true, -1}};

constexpr const char* kGround[] = {"dirttl.def", "sandtl.def", "grastl.def", "snowtl.def", "swmptl.def", "rougtl.def", "subbtl.def",
                                   "lavatl.def", "watrtl.def", "rocktl.def", "clrrvr.def", "mudrvr.def", "lavrvr.def", "dirtrd.def",
                                   "gravrd.def", "cobbrd.def", "edg.def",    "tshrc.def",  "tshre.def"};

struct Shot {
    int sx = 0, sy = 0, sw = 0, sh = 0, dx = 0, dy = 0;
    bool flip = false, flag = false;
    uint16_t colour = 0;
};

void CallImage(int fn, void* def, int group, int frame, const Shot& s, ui::Bitmap16& to) {
    const ref::Addr at{kGuarded[fn].at, 0};
    void* const px = to.Bytes(0, 0);
    const int w = to.Width(), h = to.Height(), pitch = to.Pitch(), flip = s.flip, flag = s.flag, c = s.colour;
    const auto call = [&](auto... rest) { ref::CallThis<void>(at, def, rest...); };
    switch (fn) {
    case kDraw:
    case kSpell: call(group, frame, s.sx, s.sy, s.sw, s.sh, px, s.dx, s.dy, w, h, pitch, flip, flag); break;
    case kCreature: call(group, frame, s.sx, s.sy, s.sw, s.sh, px, s.dx, s.dy, w, h, pitch, flip, c); break;
    case kFlag: call(frame, s.sx, s.sy, s.sw, s.sh, px, s.dx, s.dy, w, h, pitch, c, flip); break;
    case kPointer: call(frame, px, s.dx, s.dy, w, h, pitch, flip); break;
    case kAdvObj:
    case kObjShadow:
    case kInterface: call(frame, s.sx, s.sy, s.sw, s.sh, px, s.dx, s.dy, w, h, pitch, flip); break;
    case kTile: call(frame, s.sx, s.sy, s.sw, s.sh, px, s.dx, s.dy, w, h, pitch, flip, flag); break;
    case kShroud: call(frame, s.sx, s.sy, s.sw, s.sh, px, s.dx, s.dy, w, h, pitch, flip, 0); break;
    default: call(group, frame, s.sx, s.sy, s.sw, s.sh, px, s.dx, s.dy, w, h, pitch, flip); break;
    }
}

// Ours: the functions the game draws with.
void CallOurs(int fn, const res::Def& d, int group, int frame, const Shot& s, ui::Bitmap16& to, const res::BlendMasks& m) {
    namespace adv = ui::advmap;
    adv::AdvMapView v;
    adv::AdvMapWorld w;
    w.screen = &to, w.blend = m;
    switch (fn) {
    case kDraw: ui::SpriteDraw(d, m, group, frame, s.sx, s.sy, s.sw, s.sh, to, s.dx, s.dy, s.flip, s.flag); break;
    case kCreature: ui::SpriteDrawCreature(d, m, group, frame, s.sx, s.sy, s.sw, s.sh, to, s.dx, s.dy, s.flip, s.colour); break;
    case kAdvObj: ui::SpriteDrawAdvObj(d, m, frame, s.sx, s.sy, s.sw, s.sh, to, s.dx, s.dy, s.flip); break;
    case kFlag: adv::DrawAdvObjFrame(v, w, d, frame, s.sx, s.sy, s.sw, s.sh, s.dx, s.dy, s.colour); break;
    case kObjShadow: adv::DrawAdvObjShadowFrame(v, w, d, frame, s.sx, s.sy, s.sw, s.sh, s.dx, s.dy); break;
    case kPointer: ui::SpriteDrawPointer(d, m, frame, to, s.dx, s.dy, s.flip); break;
    case kInterface: ui::SpriteDrawInterface(d, m, frame, s.sx, s.sy, s.sw, s.sh, to, s.dx, s.dy, s.flip); break;
    case kTile: adv::DrawTileFrame(v, w, d, frame, s.sx, s.sy, s.sw, s.sh, s.dx, s.dy, s.flip, s.flag, false); break;
    case kShroud: adv::DrawShroudFrame(v, w, d, frame, s.sx, s.sy, s.sw, s.sh, s.dx, s.dy, s.flip); break;
    case kHero: ui::SpriteDrawHero(d, m, group, frame, s.sx, s.sy, s.sw, s.sh, to, s.dx, s.dy, s.flip); break;
    case kHeroShadow: adv::DrawHeroShadowChecked(v, w, &d, group, frame, s.sx, s.sy, s.sw, s.sh, s.dx, s.dy, s.flip); break;
    case kHeroAlpha: adv::DrawHeroAlphaChecked(v, w, &d, group, frame, s.sx, s.sy, s.sw, s.sh, s.dx, s.dy, s.flip); break;
    case kSpell:  // combat_screen.cpp's DrawSpellEffect
        if (const res::DefFrame* f = ui::SpriteFrame(d, group, frame))
            res::DefDrawTransparent(*f, ui::BlitTo(to, s.sx, s.sy, s.sw, s.sh, s.dx, s.dy), d.pal16, m, s.flip, s.flag);
        break;
    }
}

// The colours of two surfaces (32 bits: not the unused byte).
bool SamePicture(const ui::Bitmap16& a, const ui::Bitmap16& b) {
    for (int y = 0; y < a.Height(); ++y)
        for (int x = 0; x < a.Width(); ++x)
            if ((a.PixelRgb(x, y) ^ b.PixelRgb(x, y)) & 0xffffff) return false;
    return true;
}
void Noise(std::mt19937& r, ui::Bitmap16& b) {
    for (int y = 0; y < b.Height(); ++y)
        for (int i = 0; i < b.Width() * b.PixelBytes(); ++i) b.Bytes(0, y)[i] = uint8_t(r());
}
void Copy(const ui::Bitmap16& from, ui::Bitmap16& to) { from.Draw(0, 0, from.Width(), from.Height(), to, 0, 0, false); }

std::vector<uint32_t> GuardHooks() {
    std::vector<uint32_t> a;
    for (const Guarded& g : kGuarded) a.push_back(g.at);
    return With(a);
}
}  // namespace

// Frames inside the DEF, at its limits and outside, whole DEFs and broken ones.
TEST(HdSprites_FrameGuard) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    res::LodArchive lod;
    if (!lod.Open(test::OriginalDir() + "/Data/H3sprite.lod")) SKIP("no H3sprite.lod");
    const bool deep = Deep();
    hd::OriginalWith only(GuardHooks());
    uistand::PrepareImageDecoders();
    Depth depth(deep);
    const res::BlendMasks masks = res::BlendMasks::FromFormat(res::PixelFormat::Rgb565());
    std::mt19937 r(0xc501);
    // HiRezCore's part of DrawSpellEffect's hook moves the battle's picture to its place; the canvas is 800x600.
    const int moveX = *reinterpret_cast<int32_t*>(HdSod() + 0x116b3c), moveY = *reinterpret_cast<int32_t*>(HdSod() + 0x116afc);
    int inside[kFns] = {}, drawn[kFns] = {}, outside[kFns] = {}, beyond[kFns] = {}, broken[kFns] = {}, bad = 0, defs = 0;
    const auto fail = [&](int fn, const std::string& what) {
        if (bad++ < 12) test::Fail(__FILE__, __LINE__, std::string(kGuarded[fn].name) + ": " + what);
    };
    const int step = test::Cases(12) >= 12 ? 1 : 12, first = int(r() % uint32_t(step));
    std::vector<int> entries;
    for (int e = 0; e < int(lod.Entries().size()); ++e) {
        // The ground's few DEFs are always there.
        const bool ground = std::any_of(std::begin(kGround), std::end(kGround), [&](const char* n) { return !_stricmp(lod.Entries()[size_t(e)].name, n); });
        if (ground || e % step == first) entries.push_back(e);
    }
    for (const int e : entries) {
        const DefPtr def = Load(lod, e);
        if (!def) continue;
        std::vector<int> groups;
        for (int g = 0; g < int(def->groups.size()); ++g)
            if (ui::SpriteFrames(*def, g) > 0) groups.push_back(g);
        if (groups.empty()) continue;
        ++defs;
        ImageDef image(*def);
        for (int fn = 0; fn < kFns; ++fn) {
            const int group = kGuarded[fn].group ? groups[r() % groups.size()] : 0, count = ui::SpriteFrames(*def, group);
            if (!count) continue;
            const auto& all = def->groups[size_t(group)].frames;
            const auto drawable = [&](const res::DefFrame* f) {
                return kGuarded[fn].format < 0 || int(f->comp) == kGuarded[fn].format || (kGuarded[fn].format == 2 && f->comp == 0);
            };
            if (!std::all_of(all.begin(), all.end(), drawable)) continue;
            const int w = int(def->width), h = int(def->height);
            const bool battle = fn == kSpell;
            const int toW = battle ? 800 + 2 * moveX : Between(r, 8, w + 40), toH = battle ? 600 + 2 * moveY : Between(r, 8, h + 40);
            for (const int frame : {0, count - 1, int(r() % uint32_t(count)), count, count + ImageDef::kPast - 1}) {
                Shot s;
                s.sw = w, s.sh = battle ? Between(r, 1, h) : h;
                s.dx = battle ? Between(r, -w, 800) : Between(r, -w, toW), s.dy = battle ? Between(r, -h, 600) : Between(r, -h, toH);
                s.flip = r() % 2 && fn != kFlag && fn != kObjShadow, s.flag = r() % 2;
                s.colour = r() % 3 ? uint16_t(r()) : 0;
                ui::Bitmap16 theirs(toW, toH), mine(toW, toH), before(toW, toH);
                Noise(r, before), Copy(before, theirs), Copy(before, mine);
                ui::Bitmap16 canvas;
                canvas.ReferencePart(mine, battle ? moveX : 0, battle ? moveY : 0, battle ? 800 : toW, battle ? 600 : toH);
                CallImage(fn, image.p(), group, frame, s, theirs);
                CallOurs(fn, *def, group, frame, s, canvas, masks);
                const std::string what = std::string(def->Name()) + " group " + std::to_string(group) + " frame " + std::to_string(frame) +
                                         " of " + std::to_string(count) + " at " + std::to_string(s.dx) + "," + std::to_string(s.dy) +
                                         (s.flip ? " mirrored" : "") + (s.flag ? " flag" : "") + " colour " + std::to_string(s.colour);
                if (frame < count) {
                    ++inside[fn], drawn[fn] += !SamePicture(theirs, before);
                    if (!SamePicture(theirs, mine)) fail(fn, "HD draws another picture: " + what);
                    continue;
                }
                // Outside the group HD only writes its log: the original goes on with the number it was given and draws
                // whatever stands there. Ours draws nothing.
                ++outside[fn];
                if (!SamePicture(mine, before)) fail(fn, "ours draws a frame outside the DEF: " + what);
                Copy(before, mine);
                CallOurs(fn, *def, group, (frame - count) % count, s, canvas, masks);
                if (!SamePicture(theirs, mine)) fail(fn, "HD does not pass the number on: " + what);
                beyond[fn] += !SamePicture(theirs, before);
            }
            // What the guard skips: no DEF, no groups, no group, no frames, no frame.
            const uint32_t table = image.Get(0x1c), frames = image.GroupRaw(group)[2];
            for (int k = 0; k < 5; ++k) {
                if (fn == kPointer && k == 0) continue;  // (checked by the other callers of the same handler)
                Shot s;
                s.sw = w, s.sh = h;
                ui::Bitmap16 theirs(toW, toH), before(toW, toH);
                Noise(r, before), Copy(before, theirs);
                const uint32_t saved = At<uint32_t>(frames);
                if (k == 1) image.Put(0x1c, 0);
                if (k == 2) image.Table()[size_t(group)] = 0;
                if (k == 3) image.GroupRaw(group)[2] = 0;
                if (k == 4) At<uint32_t>(frames) = 0;
                CallImage(fn, k ? image.p() : nullptr, group, 0, s, theirs);
                image.Put(0x1c, table), image.Table()[size_t(group)] = U(image.GroupRaw(group));
                image.GroupRaw(group)[2] = frames, At<uint32_t>(frames) = saved;
                ++broken[fn];
                if (!SamePicture(theirs, before)) fail(fn, "HD draws a broken DEF, case " + std::to_string(k));
            }
        }
    }
    // Ours over the same broken DEFs: a group that is not there and one without frames.
    res::Def empty("none.def", 0x42, 32, 32);
    empty.groups.assign(2, {});
    empty.groups[1].active = true;
    for (int fn = 0; fn < kFns; ++fn)
        for (int group : {-1, 0, 1, 2}) {
            ui::Bitmap16 before(40, 40), mine(40, 40);
            Noise(r, before), Copy(before, mine);
            Shot s;
            s.sw = s.sh = 32;
            CallOurs(fn, empty, group, 0, s, mine, masks);
            CHECK(SamePicture(mine, before));
        }
    std::printf("HdSprites_FrameGuard (%d bits): %d DEFs, the battle's canvas at %d,%d\n", deep ? 32 : 16, defs, moveX, moveY);
    for (int fn = 0; fn < kFns; ++fn) {
        std::printf("  %-20s %6d frames (%d drew), %5d outside the DEF (%d drew), %5d broken\n", kGuarded[fn].name, inside[fn],
                    drawn[fn], outside[fn], beyond[fn], broken[fn]);
        CHECK(drawn[fn] > 0 && beyond[fn] > 0 && broken[fn] > 0);
    }
    CHECK_EQ(bad, 0);
}

// advManager::drawHeroPart, drawHeroPartShadow, drawCursor, drawCursorShadow and drawCursorAlpha: HD's hooks between the
// hero's boat flag and its test, over a game whose boat may be missing, with HD's dummy boat and without.
TEST(HdSprites_HeroInBoat) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    constexpr uint32_t kGame = 0x699538, kDummyHook = 0x4ce5c0, kZeroFlag = 0x40;
    struct Hook {
        uint32_t at, rva;
        int hero;  // the register with the hero, in the hook's context
    };
    constexpr int kEbx = 3, kEsi = 6, kEdi = 7, kFlags = 9;
    constexpr Hook kHooks[] = {{0x40fdea, 0x48730, kEsi}, {0x41027a, 0x48730, kEsi}, {0x47f1f4, 0x487f0, kEdi},
                               {0x47f4d2, 0x48790, kEbx}, {0x47f6ab, 0x487f0, kEdi}};
    namespace adv = ui::advmap;
    auto game = std::make_unique<h3::map::NewMapGame>();
    adv::AdvMapWorld w;
    w.game = game.get();
    std::vector<uint8_t> image(0x4e3d0, 0);
    uint8_t boat[0x28];
    const uint32_t from = U(boat), to = U(boat + sizeof boat);
    std::memcpy(&image[0x4e3bc], &from, 4), std::memcpy(&image[0x4e3c0], &to, 4);
    Keep keep;
    keep.Set(&At<int32_t>(kGame), int32_t(U(image.data())));
    const h3::mod::Options saved = h3::mod::Current();
    constexpr int kHero = 17;
    int cases = 0, land = 0, dummies = 0;
    for (int dummy = 0; dummy < 2; ++dummy) {
        std::vector<uint32_t> hooks;
        for (const Hook& h : kHooks) hooks.push_back(h.at);
        if (dummy) hooks.push_back(kDummyHook);
        hd::OriginalWith only(hooks);
        CHECK_EQ(only.Found(), int(hooks.size()));
        h3::mod::Current().hd.loaded = true;
        h3::mod::Current().hd.sodHeroBoatDummy = dummy != 0;
        for (int active = 0; active < 2; ++active)
            for (int occupied = 0; occupied < 2; ++occupied)
                for (int owner : {kHero, 3}) {
                    std::memset(boat, 0, sizeof boat);
                    boat[0x18] = uint8_t(active), boat[0x24] = uint8_t(occupied), std::memcpy(boat + 0x20, &owner, 4);
                    h3::map::Boat b;
                    b.active = uint8_t(active), b.unknown24 = uint8_t(occupied), b.hero = owner;
                    game->map.map.objects.boats = {b};
                    for (const Hook& h : kHooks) {
                        alignas(4) uint8_t hero[0x492] = {};
                        std::memcpy(hero + 0x1a, &kHero, 4);
                        uint32_t context[10] = {};
                        context[h.hero] = U(hero);
                        const int go = reinterpret_cast<int(__stdcall*)(void*, void*)>(HdSod() + h.rva)(nullptr, context);
                        h3::game::HeroState state;
                        state.id = kHero, state.flags = adv::kHeroInBoat;
                        const h3::map::Boat* found = nullptr;
                        const bool mine = adv::HeroDrawnInBoat(w, state, found);
                        CHECK_EQ(go, 1);
                        CHECK_EQ(mine, (context[kFlags] & kZeroFlag) == 0);  // the jump of a hero without the flag
                        CHECK_EQ(mine, found != nullptr);
                        ++cases, land += !mine, dummies += mine && found != &game->map.map.objects.boats[0];
                    }
                }
    }
    h3::mod::Current() = saved;
    std::printf("HdSprites_HeroInBoat: %d cases, %d on land, %d in the dummy boat\n", cases, land, dummies);
    CHECK(land > 0 && dummies > 0);
}

namespace {
// A stand-in for patcher_x86's HiHook, as HD's handlers read one: its address (slot 0), the default function (11) and
// the caller's return address (13).
struct FakeHook {
    void** vtable;
    void* slots[16] = {};
    uint32_t original = 0, returnAddress = 0;
    explicit FakeHook(calltrap::Traps& t) : vtable(slots) {
        slots[0] = t.Thunk(1, Conv::Callee, [](const Call&) { return 0x401000u; });  // no patch stands there
        slots[11] = t.Thunk(1, Conv::Callee, [this](const Call&) { return original; });
        slots[13] = t.Thunk(1, Conv::Callee, [this](const Call&) { return returnAddress; });
    }
};
// The calls of a function in the image's code.
std::vector<uint32_t> CallsOf(uint32_t function) {
    std::vector<uint32_t> calls;
    constexpr uint32_t kCode = 0x401000, kCodeEnd = 0x639000;
    for (uint32_t a = kCode; a < kCodeEnd; ++a)
        if (At<uint8_t>(a) == 0xe8 && a + 5 + At<uint32_t>(a + 1) == function) calls.push_back(a);
    return calls;
}
struct ClockHost : ui::UiHost {
    uint32_t now = 0;
    int blits = 0;
    uint32_t Time() override { return now += 7; }
    void Blit(int, int, int, int) override { ++blits; }
};
}  // namespace

// fadeScreen from each of its callers at several screen sizes, UI.DarkTransitions on and off.
TEST(HdSprites_Fades) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    constexpr uint32_t kFade = 0x603210, kFromBlack = 0x6038a0, kInFade = 0x603251, kBattle = 0x462eb1;
    constexpr uint32_t kAdventure[] = {0x4074b6, 0x407668};
    const char* const name = reinterpret_cast<const char*>(HdSod() + 0x100818);
    CHECK(std::strstr(name, "DarkTransitions") != nullptr);
    CHECK_EQ(*HdVar(name), 1);  // as shipped
    CHECK(ui::Ui{}.darkTransitions);
    hd::OriginalWith original({});
    const std::vector<uint32_t> callers = CallsOf(kFade), direct = CallsOf(kFromBlack);
    calltrap::Traps traps;
    FakeHook hook(traps);
    int passed = 0, args = 0;
    hook.original = U(traps.Thunk(3, Conv::Callee, [&](const Call& c) {
        ++passed, args += c.ecx == 0x1234 && c.A(1) == 4;
        return 0u;
    }));
    const uint32_t fromBlack = U(traps.Thunk(1, Conv::Callee, [&](const Call& c) {
        ++passed, args += c.ecx == 0x1234 && c.A(0) == 4;
        return 0u;
    }));
    const uint32_t fadeOriginal = hook.original;
    int cases = 0, faded = 0, bad = 0;
    for (const auto& [w, h] : {std::pair{800, 600}, {807, 700}, {808, 607}, {808, 608}, {1200, 607}, {1024, 768}, {1707, 1067}})
        for (int on = 0; on < 2; ++on) {
            Keep keep;
            keep.Set(reinterpret_cast<int32_t*>(HdSod() + 0x1167e0), w), keep.Set(reinterpret_cast<int32_t*>(HdSod() + 0x116ae8), h);
            keep.Set(HdVar(name), on);
            const ui::ScreenLayout before = ui::Layout();
            ui::SetLayout(w, h);
            for (uint32_t at : callers)
                for (int inOut : {1, 0}) {
                    passed = args = 0;
                    hook.original = fadeOriginal, hook.returnAddress = at + 5;
                    reinterpret_cast<void(__stdcall*)(void*, void*, int, int, int)>(HdSod() + 0x3b8f0)(
                        &hook, reinterpret_cast<void*>(0x1234), inOut, 4, 0);
                    CHECK_EQ(args, passed);
                    ClockHost host;
                    ui::Ui u;
                    u.host = &host;
                    u.darkTransitions = on != 0;
                    ui::WindowManager wm(u);
                    u.wm = &wm;
                    std::vector<uint16_t> screen(size_t(w) * size_t(h));
                    wm.Open(-1, w, h, w * 2, screen.data());
                    host.blits = 0;
                    const bool adventure = at == kAdventure[0] || at == kAdventure[1];
                    wm.FadeScreen(inOut, 4, false, adventure);
                    ++cases, faded += passed;
                    // The battle's opening fade never plays in HD, whatever the size: ours does not call it with
                    // HD's screens (src/app/combat.cpp).
                    const bool battle = at == kBattle;
                    CHECK_EQ(battle && passed, false);
                    if ((passed != 0) != (host.blits != 0) && !battle && bad++ < 8)
                        test::Fail(__FILE__, __LINE__, std::to_string(w) + "x" + std::to_string(h) + " caller " + std::to_string(at) +
                                                           (on ? " on" : " off") + ": HD " + std::to_string(passed) + ", ours " +
                                                           std::to_string(host.blits) + " blits");
                }
            // fadeFromBlack: inside a fadeScreen that was let through always; called by itself as fadeScreen is.
            hook.original = fromBlack;
            for (uint32_t at : direct) {
                passed = args = 0, hook.returnAddress = at + 5;
                reinterpret_cast<void(__stdcall*)(void*, void*, int)>(HdSod() + 0x3b830)(&hook, reinterpret_cast<void*>(0x1234), 4);
                CHECK_EQ(passed, int(at == kInFade || (on && (w < 0x328 || h < 0x260))));
            }
            ui::SetLayout(before.w, before.h);
        }
    std::printf("HdSprites_Fades: %d callers, fadeFromBlack has %d; %d cases, %d faded, %d differ\n", int(callers.size()),
                int(direct.size()), cases, faded, bad);
    CHECK(callers.size() > 10 && faded > 0 && faded < cases);
    CHECK_EQ(bad, 0);
}

// ---- HD_SCX2.dll ----

namespace {
constexpr uint32_t kMouse = 0x6992b0, kHotSpots = 0x67ffa0;
constexpr size_t kMouseSet = 0x4c, kMouseFrame = 0x50, kMouseSprite = 0x54, kMouseHidden = 0x68, kMouseLock = 0x78;
constexpr uint32_t kCurrentRva = 0x1c1c0, kNothingRva = 0x1c1bc, kScalerRva = 0x1c1c8, kAlphaRva = 0x1c1b8;
HCURSOR& Current() { return *reinterpret_cast<HCURSOR*>(HdScx() + kCurrentRva); }
HCURSOR Nothing() { return *reinterpret_cast<HCURSOR*>(HdScx() + kNothingRva); }

struct Shape {
    int w = 0, h = 0, hotX = -1, hotY = -1;
    std::vector<uint32_t> px;
    uint32_t At(int x, int y) const { return x < w && y < h ? px[size_t(y * w + x)] : 0; }
};
Shape ReadCursor(HCURSOR c) {
    Shape s;
    ICONINFO i{};
    if (!c || !GetIconInfo(c, &i)) return s;
    BITMAP b{};
    if (i.hbmColor && GetObjectA(i.hbmColor, sizeof b, &b)) {
        s.w = b.bmWidth, s.h = b.bmHeight, s.hotX = int(i.xHotspot), s.hotY = int(i.yHotspot);
        s.px.resize(size_t(s.w) * size_t(s.h));
        BITMAPINFO info{};
        info.bmiHeader = {sizeof info.bmiHeader, s.w, -s.h, 1, 32, BI_RGB};
        HDC dc = GetDC(nullptr);
        GetDIBits(dc, i.hbmColor, 0, UINT(s.h), s.px.data(), &info, DIB_RGB_COLORS);
        ReleaseDC(nullptr, dc);
    }
    if (i.hbmColor) DeleteObject(i.hbmColor);
    if (i.hbmMask) DeleteObject(i.hbmMask);
    return s;
}
// "" - alike: the hot spot and every pixel of the larger of the two bitmaps.
std::string Compare(const Shape& hd, const Shape& ours) {
    char t[128];
    if (hd.px.empty() || ours.px.empty()) return "no picture";
    if (hd.hotX != ours.hotX || hd.hotY != ours.hotY) {
        std::snprintf(t, sizeof t, "hot spot HD %d,%d ours %d,%d", hd.hotX, hd.hotY, ours.hotX, ours.hotY);
        return t;
    }
    for (int y = 0; y < std::max(hd.h, ours.h); ++y)
        for (int x = 0; x < std::max(hd.w, ours.w); ++x)
            if (hd.At(x, y) != ours.At(x, y)) {
                std::snprintf(t, sizeof t, "pixel %d,%d HD %08x ours %08x", x, y, hd.At(x, y), ours.At(x, y));
                return t;
            }
    return "";
}
// The largest corner of what is seen.
std::pair<int, int> Extent(const Shape& s) {
    int w = 0, h = 0;
    for (int y = 0; y < s.h; ++y)
        for (int x = 0; x < s.w; ++x)
            if (s.At(x, y) >> 24) w = std::max(w, x + 1), h = std::max(h, y + 1);
    return {w, h};
}

// The image's mouse manager for HD's functions, open and with nothing drawn.
struct Mouse {
    alignas(8) uint8_t raw[0x200] = {};
    Keep keep;
    Mouse() {
        InitializeCriticalSection(reinterpret_cast<CRITICAL_SECTION*>(raw + kMouseLock));
        I(0x34) = 1, I(kMouseSet) = I(kMouseFrame) = -1, I(kMouseHidden) = 1;
        keep.Set(&At<int32_t>(kMouse), int32_t(U(raw)));
        keep.Set(reinterpret_cast<int32_t*>(&Current()), int32_t(U(Current())));
    }
    ~Mouse() { DeleteCriticalSection(reinterpret_cast<CRITICAL_SECTION*>(raw + kMouseLock)); }
    int32_t& I(size_t at) { return *reinterpret_cast<int32_t*>(raw + at); }
};

#define HD_CURSOR_STAND()                                                               \
    if (!HdSod() || !HdScx()) SKIP("HD_SCX2.dll not loaded");                           \
    if (!*reinterpret_cast<void**>(HdScx() + kScalerRva)) SKIP("HD_SCX2 did not start"); \
    CHECK_EQ(int(HdScx()[kAlphaRva]), 1)
}  // namespace

// Every pointer of the game through mouseManager::setPointer and loadFrame with HD's hooks: the cursor HD gives Windows.
TEST(HdSprites_Cursors) {
    HD_CURSOR_STAND();
    res::LodArchive lod;
    if (!lod.Open(test::OriginalDir() + "/Data/H3sprite.lod")) SKIP("no H3sprite.lod");
    constexpr uint32_t kSetPointer = 0x50cea0, kUpdate = 0x50cf90, kLoadFrame = 0x50dab0, kHide = 0x50d740, kGetSprite = 0x55c9c0;
    const bool deep = Deep();
    Keep size;  // the game's own size
    size.Set(HdVar("HD.SRez.X"), *HdVar("HD.Rez.X")), size.Set(HdVar("HD.SRez.Y"), *HdVar("HD.Rez.Y"));
    std::vector<std::array<int32_t, 2>> hotSpots(5 * 144);
    std::memcpy(hotSpots.data(), reinterpret_cast<const void*>(uintptr_t(kHotSpots)), hotSpots.size() * sizeof hotSpots[0]);
    hd::OriginalWith only(With({kSetPointer, kUpdate, kLoadFrame}));
    uistand::PrepareImageDecoders();
    Depth depth(deep);
    const res::BlendMasks masks = res::BlendMasks::FromFormat(res::PixelFormat::Rgb565());
    using Manager = ui::advmap::MouseManager;
    std::vector<DefPtr> defs;
    std::vector<std::unique_ptr<ImageDef>> images;
    calltrap::Traps traps;
    void* vtable[4] = {};
    for (void*& f : vtable) f = traps.Thunk(0, Conv::Callee, [](const Call&) { return 0u; });  // Release
    for (const char* n : Manager::kSetSprites) {
        defs.push_back(Load(lod, n));
        if (!defs.back()) {
            test::Fail(__FILE__, __LINE__, std::string("no ") + n);
            return;
        }
        images.push_back(std::make_unique<ImageDef>(*defs.back()));
        images.back()->Put(0, U(vtable));
    }
    Mouse mouse;
    int hidden = 0;
    traps.Add(kHide, 0, Conv::Callee, [&](const Call&) { return ++hidden, 0u; });
    traps.Add(kGetSprite, 0, Conv::Callee, [&](const Call& c) {
        for (size_t i = 0; i < defs.size(); ++i)
            if (!_stricmp(reinterpret_cast<const char*>(uintptr_t(c.ecx)), Manager::kSetSprites[i])) return U(images[i]->p());
        return 0u;
    });
    int compared = 0, bad = 0, seen = 0;
    const auto check = [&](int set, int frame, const std::string& how) {
        const std::array<int32_t, 2> hot = app::PointerHotSpot(hotSpots, set, frame);
        const app::CursorPicture p = app::CursorFromFrame(*defs[size_t(set)], masks, frame, hot[0], hot[1]);
        void* const mine = app::MakeCursor(p);
        const Shape hd = ReadCursor(Current()), ours = ReadCursor(static_cast<HCURSOR>(mine));
        app::DestroyCursor(mine);
        const std::string why = Compare(hd, ours);
        ++compared, seen += Extent(hd).first > 0;
        if (!why.empty() && bad++ < 8)
            test::Fail(__FILE__, __LINE__, how + " set " + std::to_string(set) + " frame " + std::to_string(frame) + ": " + why);
    };
    for (int round = 0; round < 2; ++round)  // made, then taken from HD's table
        for (int set = 0; set < 5; ++set)
            for (int frame = 0; frame < ui::SpriteFrames(*defs[size_t(set)], 0); ++frame) {
                ref::CallThis<void>(ref::Addr{kSetPointer, 0}, static_cast<void*>(mouse.raw), frame, set);
                const int shown = set == Manager::kSpellSet ? 0 : frame;  // the spells' set starts at its first frame
                CHECK_EQ(mouse.I(kMouseSet), set);
                CHECK_EQ(mouse.I(kMouseFrame), shown);
                CHECK(Current() != Nothing());
                check(set, shown, "setPointer");
                if (set != Manager::kSpellSet) continue;
                ref::CallThis<void>(ref::Addr{kLoadFrame, 0}, static_cast<void*>(mouse.raw), frame);  // checkUpdate's step
                check(set, frame, "loadFrame");
            }
    CHECK(hidden > 0);
    std::printf("HdSprites_Cursors (%d bits): %d cursors compared, %d with a picture, %d differ\n", deep ? 32 : 16, compared, seen, bad);
    CHECK(seen > 100);
    CHECK_EQ(bad, 0);
}

// HD_SCX2 0x020019f0 at the scales of a picture stretched to the monitor: the size and the hot spot.
TEST(HdSprites_CursorScale) {
    HD_CURSOR_STAND();
    res::LodArchive lod;
    if (!lod.Open(test::OriginalDir() + "/Data/H3sprite.lod")) SKIP("no H3sprite.lod");
    const bool deep = Deep();
    hd::OriginalWith only(With({}));
    uistand::PrepareImageDecoders();
    Depth depth(deep);
    const res::BlendMasks masks = res::BlendMasks::FromFormat(res::PixelFormat::Rgb565());
    const app::Size rez{*HdVar("HD.Rez.X"), *HdVar("HD.Rez.Y")};
    int compared = 0, limited = 0, bad = 0;
    for (const char* name : {"crdeflt.def", "cradvntr.def", "crcombat.def", "crspell.def", "artifact.def"}) {
        const DefPtr def = Load(lod, name);
        if (!def) return test::Fail(__FILE__, __LINE__, std::string("no ") + name);
        ImageDef image(*def);
        for (const app::Size to : {rez, app::Size{rez.w * 3 / 2, rez.h * 3 / 2}, app::Size{rez.w * 2, rez.h * 2},
                                   app::Size{rez.w * 9 / 4, rez.h * 2}, app::Size{rez.w * 3, rez.h * 3}, app::Size{rez.w * 5, rez.h * 5},
                                   app::Size{rez.w + 1, rez.h}})
            for (int frame = 0; frame < std::min(4, ui::SpriteFrames(*def, 0)); ++frame) {
                const int hotX = (frame * 7) % int(def->width), hotY = (frame * 11) % int(def->height);
                Keep keep;
                keep.Set(HdVar("HD.SRez.X"), to.w), keep.Set(HdVar("HD.SRez.Y"), to.h);
                const HCURSOR made = reinterpret_cast<HCURSOR(__stdcall*)(void*, int, int, int)>(HdScx() + 0x19f0)(image.p(), frame, hotX, hotY);
                const Shape hd = ReadCursor(made);
                if (made) DestroyIcon(made);
                const app::CursorPicture one = app::CursorFromFrame(*def, masks, frame, hotX, hotY);
                const app::CursorPicture p = app::ScaleCursor(one, rez, to, app::OutputFilter::kSharp);
                ++compared, limited += p.w == 128 || p.h == 128;
                Shape ours{p.w, p.h, p.hotX, p.hotY, p.pixels};
                const auto [hw, hh] = Extent(hd);
                const auto [ow, oh] = Extent(ours);
                // The edges of an enlarged picture may fall a pixel or two apart: another enlarger.
                const int apart = to == rez ? 0 : 1 + std::max(p.w / one.w, p.h / one.h);
                if ((hd.hotX != p.hotX || hd.hotY != p.hotY || std::abs(hw - ow) > apart || std::abs(hh - oh) > apart) && bad++ < 8)
                    test::Fail(__FILE__, __LINE__, std::string(name) + " frame " + std::to_string(frame) + " at " + std::to_string(to.w) + "x" +
                                                       std::to_string(to.h) + ": HD " + std::to_string(hw) + "x" + std::to_string(hh) + " hot " +
                                                       std::to_string(hd.hotX) + "," + std::to_string(hd.hotY) + ", ours " + std::to_string(ow) +
                                                       "x" + std::to_string(oh) + " hot " + std::to_string(p.hotX) + "," + std::to_string(p.hotY));
            }
    }
    std::printf("HdSprites_CursorScale (%d bits): %d cursors compared, %d at the largest size, %d differ\n", deep ? 32 : 16, compared,
                limited, bad);
    CHECK(limited > 0);
    CHECK_EQ(bad, 0);
}

// When HD's cursor is shown: the window's WM_SETCURSOR, the blits and the mouse's updates under it, the quick views; the
// two instructions that made the pointer's x even.
TEST(HdSprites_CursorShown) {
    HD_CURSOR_STAND();
    uint8_t* const scx = HdScx();
    calltrap::Traps traps;
    FakeHook hook(traps);
    Mouse mouse;
    const HCURSOR arrow = LoadCursorA(nullptr, IDC_ARROW), cross = LoadCursorA(nullptr, IDC_CROSS);
    const HCURSOR before = GetCursor();
    // Nothing(): no pixel of it is seen.
    CHECK(Nothing() != nullptr);
    CHECK_EQ(Extent(ReadCursor(Nothing())).first, 0);

    uint32_t message = 0;
    hook.original = U(traps.Thunk(4, Conv::Callee, [&](const Call& c) { return message = c.A(1), 77u; }));
    const auto window = reinterpret_cast<int(__stdcall*)(int, uint32_t, int, int)>(scx + 0x22d0);
    Keep installed;  // the handler takes its hook from here
    installed.Set(reinterpret_cast<int32_t*>(scx + 0x1c1d8), int32_t(U(&hook)));
    Current() = cross;
    for (uint32_t m : {uint32_t(WM_SETCURSOR), uint32_t(WM_MOUSEMOVE), uint32_t(WM_PAINT)}) {
        SetCursor(arrow);
        CHECK_EQ(window(1, m, 2, 3), 77);  // the original's procedure runs in any case
        CHECK_EQ(message, m);
        CHECK(GetCursor() == (m == WM_SETCURSOR ? cross : arrow));
    }

    int hiddenInside = -1, calls = 0;
    hook.original = U(traps.Thunk(0, Conv::Callee, [&](const Call&) { return ++calls, hiddenInside = mouse.I(kMouseHidden), 0u; }));
    const auto blit = reinterpret_cast<void(__stdcall*)(void*, void*)>(scx + 0x1c30);
    for (int hidden : {0, 1, 3}) {
        mouse.I(kMouseHidden) = hidden;
        Current() = cross;
        blit(&hook, nullptr);
        CHECK_EQ(hiddenInside, 1);  // the original's pointer is not drawn over the blit
        CHECK_EQ(mouse.I(kMouseHidden), hidden);
        Current() = Nothing();
        blit(&hook, nullptr);
        CHECK_EQ(hiddenInside, hidden);  // without a cursor of its own: the original's pointer
    }
    CHECK_EQ(calls, 6);

    calls = 0;
    hook.original = U(traps.Thunk(1, Conv::Callee, [&](const Call&) { return ++calls, 0u; }));
    const auto update = reinterpret_cast<void(__stdcall*)(void*, void*, int)>(scx + 0x1eb0);
    Current() = cross, update(&hook, mouse.raw, 1);
    CHECK_EQ(calls, 0);
    Current() = Nothing(), update(&hook, mouse.raw, 1);
    CHECK_EQ(calls, 1);

    HCURSOR inside = nullptr;
    hook.original = U(traps.Thunk(1, Conv::Callee, [&](const Call&) { return inside = GetCursor(), 0u; }));
    SetCursor(cross);
    reinterpret_cast<void(__stdcall*)(void*, void*, void*)>(scx + 0x2310)(&hook, nullptr, nullptr);
    CHECK(inside == Nothing());
    CHECK(GetCursor() == cross);
    SetCursor(before);

    for (uint32_t at : {0x50d004u, 0x50d825u}) {
        for (uint32_t i = 0; i < 3; ++i) CHECK_EQ(int(At<uint8_t>(at + i)), 0x90);
        hd::OriginalWith original({});
        CHECK_EQ(int(At<uint8_t>(at)), 0x83);  // and reg, 0xfffffffe
        CHECK_EQ(int(At<uint8_t>(at + 2)), 0xfe);
    }
    // Ours: the pointer's x as the mouse has it, odd ones too.
    const app::Viewport v = app::FitViewport(800, 600, 800, 600);
    for (int x = 0; x < 800; ++x) {
        int sx = -1, sy = -1;
        app::MapToSurface(v, 800, 600, x, 5, sx, sy);
        CHECK_EQ(sx, x);
    }
}

// HD.Misc.Misc's byte 0x683cac: the video table's "Credits" is a Smacker file (this exe, unlike GOG's, says Bink). The
// whole table of the running image against ours.
TEST(HdSprites_VideoTable) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    constexpr uint32_t kTable = 0x683a10, kCreditsBink = 0x683cac;
    struct Row {
        const char *stem, *audio;
        uint8_t flags[4], rest[8];
    };
    const Row* const theirs = reinterpret_cast<const Row*>(uintptr_t(kTable));
    int credits = -1;
    for (int i = 0; i < h3::av::kVideoDescriptors; ++i) {
        const h3::av::VideoDescriptor& d = h3::av::kVideoDescriptorTable[size_t(i)];
        CHECK(std::string(theirs[i].stem) == d.stem);
        CHECK(std::string(theirs[i].audio) == (d.audioStem ? d.audioStem : ""));
        const uint8_t mine[4] = {d.useBink, d.fadeInSecond, d.fadeOnAbort, d.noFrameSkip};
        if (std::memcmp(theirs[i].flags, mine, sizeof mine))
            test::Fail(__FILE__, __LINE__, std::string(d.stem) + ": other flags");
        if (U(theirs[i].flags) == kCreditsBink) credits = i;
    }
    CHECK(credits >= 0 && std::string(h3::av::kVideoDescriptorTable[size_t(credits)].stem) == "Credits");
    hd::OriginalWith original({});
    CHECK_EQ(int(At<uint8_t>(kCreditsBink)), 1);
}

// Diff test of advManager::advManager GOG 0x406df0 (ui::advmap::ConstructAdvMapView, GOG only): the image's
// constructor runs over a buffer filled with a pattern (twice, with two patterns: what it does not write keeps the
// pattern) and g_completeDrawEnabled cleared; every field the port's view, sprites and sound cache model must come out
// as the port's constructor leaves them, and the fields it leaves alone must keep the pattern.
#include <cstring>
#include <string>
#include <vector>

#include "difftest/ref_image.h"
#include "difftest/ui_stand.h"
#include "h3/adv/env_sounds.h"
#include "h3/ui/advmap/adv_view.h"
#include "test.h"

namespace {
constexpr uint32_t kCtor = 0x406df0, kGame = 0x6994e8, kCompleteDrawEnabled = 0x6989c0;
}

TEST(Diff_AdvManagerCtor) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    using namespace h3::ui::advmap;
    int bad = 0;
    auto fail = [&](const std::string& what) {
        if (bad++ < 10) test::Fail(__FILE__, __LINE__, what);
    };
    const uint32_t savedGame = uistand::At<uint32_t>(kGame), savedDraw = uistand::At<uint32_t>(kCompleteDrawEnabled);
    std::vector<uint8_t> game(0x80000, 0);
    uistand::At<uint32_t>(kGame) = uint32_t(uintptr_t(game.data()));
    for (const uint8_t pattern : {uint8_t(0xcc), uint8_t(0x5a)}) {
        std::vector<uint8_t> a(0x600, pattern);
        uistand::At<int32_t>(kCompleteDrawEnabled) = 0;
        ref::CallThis<void*>(kCtor, static_cast<void*>(a.data()));
        AdvMapView v;
        v.advCommand = 7, v.movingObjectIndex = 3, v.movingObjectSequence = 4, v.drawCursor = 1, v.cursorFrameCount = 9;
        v.scrollX = v.scrollY = 5, v.animCtr = 11, v.heroMoving = 1, v.debugShowFps = 1, v.debugViewAll = 1;
        v.radarOrigin = Point::Make(3, 4, 1);
        AdvMapSprites s;
        int32_t completeDrawEnabled = 0;
        ConstructAdvMapView(v, s, completeDrawEnabled);
        auto i32 = [&](uint32_t off) {
            int32_t x;
            std::memcpy(&x, a.data() + off, 4);
            return x;
        };
        auto eq = [&](uint32_t off, int32_t mine, const char* what) {
            if (i32(off) != mine)
                fail(std::string(what) + " +" + std::to_string(off) + ": image " + std::to_string(i32(off)) + ", port " +
                     std::to_string(mine));
        };
        auto eq8 = [&](uint32_t off, int mine, const char* what) {
            if (a[off] != uint8_t(mine)) fail(std::string(what) + " (byte) +" + std::to_string(off));
        };
        eq(0x40, v.advCommand, "advCommand");
        eq8(0x3c, v.debugShowFps, "debugShowFps");
        eq8(0x3d, v.debugViewAll, "debugViewAll");
        eq(0x48, int32_t(uintptr_t(v.routeArray)), "routeArray");
        // The point's unused bits (10..15, 30..31) are not the constructor's: masked.
        const uint32_t origin = (uint32_t(uint16_t(v.radarOrigin.x)) & 0x3ff) |
                                (uint32_t(uint16_t(v.radarOrigin.y)) & 0x3ff) << 16 |
                                (uint32_t(uint16_t(v.radarOrigin.z)) & 0xf) << 26;
        if ((uint32_t(i32(0xe4)) & 0x3fff03ffu) != origin) fail("radarOrigin");
        eq(0xf4, v.scrollX, "scrollX");
        eq(0xf8, v.scrollY, "scrollY");
        eq(0x100, v.animCtr, "animCtr");
        eq8(0x1ec, v.drawCursor, "drawCursor");
        eq(0x200, v.cursorFrameCount, "cursorFrameCount");
        eq(0x218, v.movingObjectIndex, "movingObjectIndex");
        eq(0x21c, v.movingObjectSequence, "movingObjectSequence");
        eq8(0x390, v.heroMoving, "heroMoving");
        // The sprite slots (AdvMapSprites mirrors +0x60..+0x1ec; the rivers' and roads' entry 0 keeps the pattern).
        const std::vector<AdvMapSpriteName> names = AdvMapSpriteNames(s);
        for (const AdvMapSpriteName& n : names) {
            if (*n.slot) fail(std::string("port slot ") + n.name);
            const uintptr_t off = uintptr_t(n.slot) - uintptr_t(&s);
            uint32_t at = 0;
            if (n.slot == &s.movingObject) {
                // m_movingObjectSprite +0xe0 is not written (advManager::open loads it).
                if (uint32_t(i32(0xe0)) != pattern * 0x01010101u) fail("moving object sprite written");
                continue;
            }
            if (off < offsetof(AdvMapSprites, movingObject))
                at = 0x60 + uint32_t(off / sizeof(void*)) * 4;
            else
                at = 0x10c + uint32_t((off - offsetof(AdvMapSprites, heroes)) / sizeof(void*)) * 4;
            eq(at, 0, n.name);
        }
        const uint32_t pat = pattern * 0x01010101u;
        if (uint32_t(i32(0x88)) != pat || uint32_t(i32(0x9c)) != pat) fail("river / road entry 0 written");
        // The looped samples (+0x248, 70) empty; the walk samples (+0x360): the constructor clears ten of eleven.
        const h3::adv::EnvSounds sounds;
        for (int i = 0; i < h3::adv::kEnvSoundCount; ++i)
            if ((i32(0x248 + 4 * i) != 0) != sounds.loaded[size_t(i)]) fail("looped sample " + std::to_string(i));
        for (int i = 0; i < 10; ++i) eq(0x360 + 4 * i, 0, "walk sample");
        if (uint32_t(i32(0x360 + 40)) != pat) fail("walk sample 10 written");
        if (uistand::At<int32_t>(kCompleteDrawEnabled) != completeDrawEnabled) fail("g_completeDrawEnabled");
    }
    uistand::At<uint32_t>(kGame) = savedGame;
    uistand::At<uint32_t>(kCompleteDrawEnabled) = savedDraw;
    CHECK_EQ(bad, 0);
}

#include "h3/ui/advmap/adv_view.h"

#include <cstring>
#include <iterator>

namespace h3::ui::advmap {

std::vector<AdvMapSpriteName> AdvMapSpriteNames(AdvMapSprites& s) {
    static const char* const kGround[kTerrainCount] = {"dirttl.def", "sandtl.def", "grastl.def", "snowtl.def",
                                                       "swmptl.def", "rougtl.def", "subbtl.def", "lavatl.def",
                                                       "watrtl.def", "rocktl.def"};
    static const char* const kRiver[5] = {"", "clrrvr.def", "icyrvr.def", "mudrvr.def", "lavrvr.def"};
    static const char* const kRoad[4] = {"", "dirtrd.def", "gravrd.def", "cobbrd.def"};
    static const char* const kHeroes[kHeroClassCount] = {
        "ah00_.def", "ah01_.def", "ah02_.def", "ah03_.def", "ah04_.def", "ah05_.def", "ah06_.def", "ah07_.def", "ah08_.def",
        "ah09_.def", "ah10_.def", "ah11_.def", "ah12_.def", "ah13_.def", "ah14_.def", "ah15_.def", "ah16_.def", "ah17_.def"};
    static const char* const kFlags[kPlayerCount] = {"af00.def", "af01.def", "af02.def", "af03.def",
                                                     "af04.def", "af05.def", "af06.def", "af07.def"};
    static const char* const kBoatFlags[3][kPlayerCount] = {
        {"abf01l.def", "abf01g.def", "abf01r.def", "abf01d.def", "abf01b.def", "abf01p.def", "abf01w.def", "abf01k.def"},
        {"abf02l.def", "abf02g.def", "abf02r.def", "abf02d.def", "abf02b.def", "abf02p.def", "abf02w.def", "abf02k.def"},
        {"abf03l.def", "abf03g.def", "abf03r.def", "abf03d.def", "abf03b.def", "abf03p.def", "abf03w.def", "abf03k.def"}};
    static const char* const kBoats[3] = {"ab01_.def", "ab02_.def", "ab03_.def"};
    static const char* const kFroth[3] = {"abm01_.def", "abm02_.def", "abm03_.def"};
    static const char* const kGems[4] = {"agemul.def", "agemur.def", "agemll.def", "agemlr.def"};

    std::vector<AdvMapSpriteName> n;
    n.push_back({"avwattak.def", &s.movingObject});
    for (int i = 0; i < kTerrainCount; ++i) n.push_back({kGround[i], &s.ground[size_t(i)]});
    for (int i = 1; i < 5; ++i) n.push_back({kRiver[i], &s.river[size_t(i)]});
    for (int i = 1; i < 4; ++i) n.push_back({kRoad[i], &s.road[size_t(i)]});
    n.push_back({"edg.def", &s.border});
    n.push_back({"adag.def", &s.arrow});
    for (int i = 0; i < 4; ++i) n.push_back({kGems[i], &s.gems[size_t(i)]});
    n.push_back({"tshrc.def", &s.star});
    n.push_back({"tshre.def", &s.cloud});
    for (int i = 0; i < kHeroClassCount; ++i) n.push_back({kHeroes[i], &s.heroes[size_t(i)]});
    for (int i = 0; i < 3; ++i) {
        n.push_back({kBoats[i], &s.boats[size_t(i)]});
        n.push_back({kFroth[i], &s.froth[size_t(i)]});
        for (int j = 0; j < kPlayerCount; ++j) n.push_back({kBoatFlags[i][j], &s.boatFlags[size_t(i)][size_t(j)]});
    }
    for (int i = 0; i < kPlayerCount; ++i) n.push_back({kFlags[i], &s.flags[size_t(i)]});
    n.push_back({"radar.def", &s.radar});
    return n;
}

// g_advCachedGraphicNames GOG 0x65f4c4 (entry 26 is pskill.def a second time).
const char* const kAdvCachedGraphicNames[] = {
    "diboxbck.pcx", "dialgbox.def", "iokay.def",    "icancel.def",  "resource.def", "artifact.def", "spells.def",
    "crest58.def",  "pskill.def",   "twcrport.def", "secskill.def", "imrlb.def",    "ilckb.def",    "heroqvbk.pcx",
    "ilck22.def",   "imrl22.def",   "cprsmall.def", "townqvbk.pcx", "itpt.def",     "itmtl.def",    "itmcl.def",
    "CrStkPu.pcx",  "iViewCr.def",  "iViewCr2.def", "resour82.def", "spellScr.def", "pskill.def",   "secsk82.def",
    "imrl82.def",   "ilck82.def",   "HALLCSTL.def", "HALLRAMP.def", "HALLtowr.def", "HALLINFR.def", "HALLNECR.def",
    "HALLDUNG.def", "HALLSTRN.def", "HALLFORT.def"};

bool LoadAdvMapSprites(res::ResourceContext& ctx, AdvMapSprites& s, const std::function<void()>& progress) {
    bool ok = true;
    const auto tick = [&progress] {  // incProgressBar(1) GOG 0x4ed2a0
        if (progress) progress();
    };
    constexpr size_t kCachedGraphicTick = 19, kCursorIconTick = 9;  // advManager::EAdventureOpenProgress
    // advManager::open GOG 0x406fd0, before the map's DEFs: each cached graphic through GetSprite when its reversed
    // name starts with "fed" (case ignored: the name ends in "def"), else GetBitmap816 (null pointers are kept, as the
    // original pushes them).
    s.cachedGraphics.clear();
    s.cachedGraphics.reserve(std::size(kAdvCachedGraphicNames));
    constexpr char kDefExtension[] = "def";
    constexpr size_t kDefExtensionLength = sizeof kDefExtension - 1;
    for (const char* name : kAdvCachedGraphicNames) {
        const size_t n = std::strlen(name);
        const bool def = n >= kDefExtensionLength &&
                         _strnicmp(name + n - kDefExtensionLength, kDefExtension, kDefExtensionLength) == 0;
        s.cachedGraphics.push_back(def ? static_cast<res::ResourceItem*>(res::LoadDef(ctx, name))
                                       : static_cast<res::ResourceItem*>(res::LoadPcx8(ctx, name)));
        if (!s.cachedGraphics.back()) ok = false;
        if (s.cachedGraphics.size() == kCachedGraphicTick + 1) tick();
    }
    tick();
    for (const AdvMapSpriteName& n : AdvMapSpriteNames(s)) {
        *n.slot = res::LoadDef(ctx, n.name);
        if (!*n.slot) ok = false;
        // After the ground, river and road tiles, the single icons (the cloud is the last), the tenth hero class, all of
        // them, and the boats.
        for (const res::Def** last : {&s.ground.back(), &s.river[4], &s.road[3], &s.cloud, &s.heroes[kCursorIconTick],
                                      &s.heroes.back(), &s.boatFlags[2].back()})
            if (n.slot == last) tick();
    }
    return ok;
}

void ConstructAdvMapView(AdvMapView& v, AdvMapSprites& s, int32_t& completeDrawEnabled) {
    // not ported: baseManager::baseManager GOG 0x44d530 - the manager's base (the executive's list is h3/ui/executive).
    v.radarOrigin = Point{};
    v.scrollX = v.scrollY = 0;
    v.animCtr = 0;
    v.advCommand = -1;
    v.drawCursor = 0;
    v.debugShowFps = 0;
    v.debugViewAll = 0;
    v.heroMoving = 0;
    v.routeArray = nullptr;
    v.routeCount = 0;
    v.cursorFrameCount = 0;
    v.movingObjectIndex = -1;
    v.movingObjectSequence = -1;
    s = AdvMapSprites{};
    completeDrawEnabled = 1;
}

void CloseAdvMapSprites(res::ResourceContext& ctx, AdvMapSprites& s, int32_t preserveMode) {
    // not ported (the host's): TAdventureMapWindow::clearBottomView GOG 0x403ee0.
    // not ported (sound only; h3_game's RunAdventure requests it before this): switchAmbientMusic GOG 0x59a1e0.
    // not ported (sound only; the same): soundManager::stopAllSamples GOG 0x599d90.
    // not ported (the host's: Game's close calls app.wm->RemoveWindow): heroWindowManager::removeWindow GOG 0x6024a0.
    // not ported (the host's: the window's owner frees it): the window's deleting destructor GOG 0x404140.
    auto dispose = [&](const res::Def*& d) {
        if (d) ctx.cache->Release(const_cast<res::Def*>(d));
        d = nullptr;
    };
    if (preserveMode <= 0) {
        dispose(s.radar);
        dispose(s.cloud);
        for (const res::Def*& d : s.heroes) dispose(d);
        for (res::ResourceItem* r : s.cachedGraphics)
            if (r) ctx.cache->Release(r);
        s.cachedGraphics.clear();
        dispose(s.movingObject);
        for (int i = 0; i < 3; ++i) {
            dispose(s.boats[size_t(i)]);
            dispose(s.froth[size_t(i)]);
            for (const res::Def*& d : s.boatFlags[size_t(i)]) dispose(d);
        }
        for (const res::Def*& d : s.flags) dispose(d);
    }
    for (int i = 1; i < 5; ++i) dispose(s.river[size_t(i)]);
    for (int i = 1; i < 4; ++i) dispose(s.road[size_t(i)]);
    dispose(s.border);
    dispose(s.arrow);
    for (const res::Def*& d : s.gems) dispose(d);
    for (const res::Def*& d : s.ground) dispose(d);
}

void ReleaseAdvMapSprites(res::ResourceContext& ctx, AdvMapSprites& s) {
    for (res::ResourceItem* r : s.cachedGraphics)
        if (r) ctx.cache->Release(r);
    s.cachedGraphics.clear();
    for (const AdvMapSpriteName& n : AdvMapSpriteNames(s)) {
        if (*n.slot) ctx.cache->Release(const_cast<res::Def*>(*n.slot));
        *n.slot = nullptr;
    }
}

}  // namespace h3::ui::advmap

// Crash probes of the adventure map's drawing (re/notes/crash_proof.md): the inlined CSprite::GetNumFrames(0) of an
// object's, a hero class's or a boat's DEF is the divisor of the animation counter (idiv, no branch before it). A DEF
// without frames in group 0 - the game's own smbal.def (a battlefield war machine) - put in an object template's, the
// hero classes' or the boats' sprite slot on both sides: the image's advManager::completeDraw / vwCompleteDraw must
// fault with an integer division by zero (the coverage run records the crash blocks before the idiv), ours must count
// the case as undefined (AdvMapView::undefined: the drawing's refusal) where the same view without the swap is not.
// GOG only (the advmap stand). The stands' setup follows Diff_AdvMapDraw and Diff_AdvViewWorld.
#include <windows.h>

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <map>
#include <random>
#include <string>
#include <utility>
#include <vector>

#include "difftest/advmap_stand.h"
#include "difftest/h3m_objects_stand.h"
#include "difftest/h3m_stand.h"
#include "difftest/newmap_stand.h"
#include "difftest/ref_image.h"
#include "difftest/throw_catch.h"
#include "h3/res/gzip.h"
#include "h3/ui/advmap/adv_cells.h"
#include "h3/ui/advmap/adv_view.h"
#include "h3/ui/sprite.h"
#include "test.h"

using namespace h3::ui::advmap;

namespace {

namespace zs {  // GOG addresses
constexpr uint32_t kGetSprite = 0x55c9c0;  // fastcall ResourceManager::GetSprite(name) (ENG; GogOf)
constexpr uint32_t kVwInit = 0x5fc240, kVwCompleteDraw = 0x5fc4c0, kBorder = 0x44ff10, kSetPointer = 0x50cca0;
constexpr uint32_t kScale = 0x68c6bc, kScaleFloat = 0x68c6b8, kMines = 0x6aab68, kTerrains = 0x6aab78;
constexpr uint32_t kResources = 0x6aab79, kHalfHeight = 0x6aab7c, kHalfWidth = 0x6aab80, kScaleLine = 0x6aab84;
constexpr uint32_t kArtifacts = 0x6aac08, kTowns = 0x6aac14, kOffsetW = 0x6aac18, kOffsetH = 0x6aac1c;
constexpr uint32_t kIcons = 0x6aac20, kMemoryBuffer = 0x6aac28, kHeroes = 0x6aac30, kObjectTraits = 0x660428;
}  // namespace zs

constexpr uint32_t kDivideByZero = 0xC0000094u;

template <class T>
T& G(uint32_t a) {
    return *reinterpret_cast<T*>(uintptr_t(a));
}

uint32_t PackPoint(Point p) {
    return (uint32_t(uint16_t(p.x)) & 0x3ff) | ((uint32_t(uint16_t(p.y)) & 0x3ff) << 16) |
           ((uint32_t(uint16_t(p.z)) & 0xf) << 26);
}

int Between(std::mt19937& r, int lo, int hi) { return lo + int(r() % uint32_t(hi - lo + 1)); }

// Sprite slots of both sides swapped for one case and put back on destruction.
class Swap {
public:
    Swap(const h3::res::Def* mine, void* theirs) : mine_(mine), theirs_(uint32_t(uintptr_t(theirs))) {}
    ~Swap() {
        for (auto& [slot, old] : ours_) *slot = old;
        for (auto& [slot, old] : defs_) *slot = old;
        for (auto& [slot, old] : image_) *slot = old;
    }
    Swap(const Swap&) = delete;
    Swap& operator=(const Swap&) = delete;
    void Ours(const h3::res::Def*& slot) {
        ours_.push_back({&slot, slot});
        slot = mine_;
    }
    void OursDef(h3::res::Def*& slot) {
        defs_.push_back({&slot, slot});
        slot = const_cast<h3::res::Def*>(mine_);
    }
    void Image(uint8_t* at) {
        uint32_t* p = reinterpret_cast<uint32_t*>(at);
        image_.push_back({p, *p});
        *p = theirs_;
    }

private:
    const h3::res::Def* mine_;
    uint32_t theirs_;
    std::vector<std::pair<const h3::res::Def**, const h3::res::Def*>> ours_;
    std::vector<std::pair<h3::res::Def**, h3::res::Def*>> defs_;
    std::vector<std::pair<uint32_t*, uint32_t>> image_;
};

struct Tally {
    int cases = 0, divides = 0, ranThrough = 0, other = 0, oursUndefined = 0, oursDrew = 0;
    std::map<uint32_t, int> eips;
};

}  // namespace

TEST(Diff_CrashProbe_ZeroFrameSprites) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    const std::vector<std::filesystem::path> maps = h3mtest::MapFiles(test::OriginalDir());
    if (maps.empty()) SKIP("no maps");
    nmtest::Stand s;
    if (!s.ok) SKIP("no game data");
    nmtest::Session session(s);
    advstand::Stand as(s);
    if (!as.Ok()) {
        test::Fail(__FILE__, __LINE__, "the view's DEFs or the stand");
        return;
    }
    // The zero-frame DEF on both sides.
    h3::res::Def* myZero = h3::res::LoadDef(s.st.rc, "smbal.def");
    void* refZero = ref::CallFast<void*>(ref::Addr{zs::kGetSprite, 0}, "smbal.def");
    if (!myZero || !refZero) {
        test::Fail(__FILE__, __LINE__, "smbal.def");
        return;
    }
    CHECK_EQ(SpriteFrameCount(*myZero, 0), 0);
    // The view world's globals, icons and scratch bitmap (Diff_AdvViewWorld's setup).
    std::vector<std::unique_ptr<advstand::SavedGlobal>> saved;
    for (uint32_t a : {zs::kScale, zs::kScaleFloat, zs::kHalfHeight, zs::kHalfWidth, zs::kOffsetW, zs::kOffsetH,
                       zs::kIcons, zs::kMemoryBuffer})
        saved.push_back(std::make_unique<advstand::SavedGlobal>(a, 4));
    for (uint32_t a : {zs::kMines, zs::kTerrains, zs::kResources, zs::kArtifacts, zs::kTowns, zs::kHeroes})
        saved.push_back(std::make_unique<advstand::SavedGlobal>(a, 1));
    saved.push_back(std::make_unique<advstand::SavedGlobal>(zs::kScaleLine, 128));
    uistand::BytePatch noPointer(zs::kSetPointer, {0xC2, 0x08, 0x00});
    h3::res::Def* myIcons = h3::res::LoadDef(s.st.rc, "VWsymbol.def");
    void* refIcons = ref::CallFast<void*>(ref::Addr{zs::kGetSprite, 0}, "VWsymbol.def");
    if (!myIcons || !refIcons) {
        test::Fail(__FILE__, __LINE__, "VWsymbol.def");
        return;
    }
    h3::ui::Bitmap16 myBuffer(64, 64);
    std::vector<uint16_t> refBufferPixels(64 * 64);
    uistand::RefBitmap refBuffer;
    refBuffer.Set(64, 64, 128, refBufferPixels.data());
    G<uint32_t>(zs::kIcons) = uint32_t(uintptr_t(refIcons));
    G<uint32_t>(zs::kMemoryBuffer) = uint32_t(uintptr_t(refBuffer.raw));
    std::vector<uint8_t> decorations(232);
    {
        const uint8_t* rows = reinterpret_cast<const uint8_t*>(uintptr_t(G<uint32_t>(zs::kObjectTraits)));
        for (size_t i = 0; i < decorations.size(); ++i) decorations[i] = rows ? rows[i * 16 + 0x0c] : 0;
    }
    alignas(4) uint8_t surface[0x40] = {}, underground[0x40] = {};
    ref::CallThis<void*>(zs::kBorder, static_cast<void*>(surface), 686, 538, 32, 32, -1, 1);
    ref::CallThis<void*>(zs::kBorder, static_cast<void*>(underground), 686, 538, 32, 32, -1, 1);

    uint8_t* g = s.ls->g;
    h3::map::NewMapGame game;
    std::map<std::string, Tally> tallies;
    int bad = 0, mapsRun = 0;
    auto fail = [&](const std::string& what) {
        if (bad++ < 10) test::Fail(__FILE__, __LINE__, what);
    };
    const size_t step = test::Full() ? 1 : 6;
    for (size_t mi = 0; mi < maps.size() && bad < 10; mi += step) {
        h3::res::GzReader gz;
        if (!gz.Open(maps[mi].string())) continue;
        const std::string name = maps[mi].filename().string();
        nmtest::MapRun run(s, session, game, mi, name, gz.Data());
        if (run.Run() != nmtest::MapRun::kRan || !run.Compare(false).empty()) continue;
        ++mapsRun;
        as.BindMap(game);
        AdvMapWorld& w = as.world;
        const int levels = game.map.map.body.underground ? 2 : 1;
        std::mt19937 r(uint32_t(mi * 6007 + 13));
        std::vector<int32_t> mapHeroes;
        for (const h3::game::HeroState& h : game.heroes)
            if (h.z >= 0 && h.owner >= 0 && h.owner < 8) mapHeroes.push_back(h.id);
        h3::map::MapObjects& objects = game.map.map.objects;
        const h3mtest::ImageVec imageDefs = h3mtest::Vec(s.ls->fm + 0x20, 4);
        const int cases = test::Full() ? 64 : 32;
        for (int k = 0; k < cases && bad < 10; ++k) {
            // The kind: 0 any object's template, 1 one without shadow cells (the shadow pass skips it: the main
            // pass's arms), 2 a flat one (the underlay pass), 3 the hero classes, 4 the player flags, 5 a hero in a
            // boat (the boats and froth), 6 the boat flags, 7 an empty boat (the boats and froth); the view:
            // completeDraw, then the view world.
            const int kind = k % 8;
            const bool viewWorld = (k / 8) % 2 == 1;
            Point at;
            std::vector<int32_t> boatHero;
            size_t object = 0, emptyBoat = 0;
            if (kind <= 2) {
                std::vector<size_t> pick;
                for (size_t i = 0; i < objects.objects.size(); ++i) {
                    const size_t t = objects.objects[i].templateIndex;
                    if (t >= objects.templates.size() || t >= objects.templateDefs.size() || t >= imageDefs.count) continue;
                    const h3::map::ObjectTemplate& tp = objects.templates[t];
                    if (kind == 1 && (tp.shadow != 0 || tp.flat)) continue;
                    if (kind == 2 && !tp.flat) continue;
                    pick.push_back(i);
                }
                if (pick.empty()) continue;
                object = pick[r() % pick.size()];
                const h3::map::MapObject& o = objects.objects[object];
                at = Point::Make(o.x, o.y, o.z);
            } else if (kind == 7) {  // a boat of the map made active and empty (drawBoatPart's own arms)
                if (objects.boats.empty() || !h3mtest::U32At(g + 0x4e3b8 + 4)) continue;
                emptyBoat = r() % objects.boats.size();
                const h3::map::Boat& b = objects.boats[emptyBoat];
                if (b.x >= 256 || b.y >= 256 || b.z > 1) continue;
                at = Point::Make(b.x, b.y, b.z);
            } else {
                if (mapHeroes.empty()) continue;
                const int32_t hero = mapHeroes[r() % mapHeroes.size()];
                const h3::game::HeroState& h = game.heroes[size_t(hero)];
                at = Point::Make(h.x, h.y, h.z);
                if (kind >= 5) {
                    if (objects.boats.empty()) continue;
                    boatHero.push_back(hero);
                }
            }
            const advstand::BoatHero inBoat(game, g, boatHero, r, 1);
            // The empty boat: active, no hero, on both sides; put back after the case.
            struct EmptyBoat {
                h3::map::Boat* ours = nullptr;
                uint8_t* image = nullptr;
                h3::map::Boat saved;
                uint8_t savedImage[0x28] = {};
                ~EmptyBoat() {
                    if (ours) *ours = saved;
                    if (image) std::memcpy(image, savedImage, 0x28);
                }
            } empty;
            if (kind == 7) {
                empty.ours = &objects.boats[emptyBoat];
                empty.saved = *empty.ours;
                empty.image = const_cast<uint8_t*>(h3mtest::Ptr(g + 0x4e3b8 + 4)) + 0x28 * emptyBoat;
                std::memcpy(empty.savedImage, empty.image, 0x28);
                empty.ours->active = 1;
                empty.ours->unknown24 = 0;
                empty.ours->hero = -1;
                empty.ours->subtype = uint8_t(r() % 3);
                empty.image[0x18] = 1;
                empty.image[0x24] = 0;
                nmtest::Put32(empty.image + 0x20, 0xffffffffu);
                empty.image[0x1a] = empty.ours->subtype;
            }
            if (kind >= 5 && !inBoat.On()) continue;
            AdvMapView v;
            v.radarOrigin = Point::Make(at.x - Between(r, 1, 17), at.y - Between(r, 1, 15), at.z);
            v.animCtr = Between(r, 0, 100000);
            const int p = Between(r, 0, 7);
            w.localPlayer = p;
            w.currentHero = w.localHero = -1;
            w.currentPlayerHuman = game.players[size_t(p)].human != 0;
            w.visibilityBit = uint8_t(1u << (r() % 8));
            w.completeDrawEnabled = 1;
            w.completeDrawAllCells = 1;
            w.drawingPuzzle = 0;
            w.specialHideCursor = 0;
            w.inViewWorld = viewWorld;
            ViewWorldState vs;
            ViewWorldLayout layout;
            alignas(4) uint8_t window[0x80] = {};
            if (viewWorld) {
                static const int kScales[3] = {7, 11, 16};
                static const float kFloats[3] = {7.68f, 11.84f, 16.0f};
                const int sc = int(r() % 3);
                vs.scale = kScales[sc];
                vs.scaleFloat = kFloats[sc];
                ViewWorldReveal(vs, 0, 0);
                vs.icons = myIcons;
                vs.memoryBuffer = &myBuffer;
                vs.decorations = &decorations;
                w.viewWorldScale = vs.scaleFloat;
                G<int32_t>(zs::kScale) = vs.scale;
                G<float>(zs::kScaleFloat) = vs.scaleFloat;
                G<uint8_t>(zs::kMines) = vs.viewMines;
                G<uint8_t>(zs::kTerrains) = vs.terrains;
                G<uint8_t>(zs::kResources) = vs.viewResources;
                G<uint8_t>(zs::kArtifacts) = vs.viewArtifacts;
                G<uint8_t>(zs::kTowns) = vs.viewTowns;
                G<uint8_t>(zs::kHeroes) = vs.viewHeroes;
            }
            as.WriteWorld(w);
            uint8_t* player = nmtest::PlayerAt(g, p);
            const uint32_t savedCurrent = h3mtest::U32At(player + 4);
            nmtest::Put32(player + 4, 0xffffffffu);
            game.players[size_t(p)].currentHero = -1;
            uistand::At<uint32_t>(advstand::g::kCurrentPlayer) = uint32_t(uintptr_t(player));
            as.Reset(uint32_t(r()));
            as.WriteView(v);
            if (viewWorld) {
                nmtest::Put32(window + 0x64, uint32_t(uintptr_t(surface)));
                nmtest::Put32(window + 0x68, uint32_t(uintptr_t(underground)));
                ViewWorldInit(vs, w, at, layout);
                if (throwcatch::CallGuarded([&] {
                        ref::CallThis<void>(zs::kVwInit, static_cast<void*>(window), PackPoint(at), 0);
                    }) != 0) {
                    fail(name + ": the view world's init faulted");
                    nmtest::Put32(player + 4, savedCurrent);
                    continue;
                }
            }
            auto drawOurs = [&](AdvMapView& mine) {
                if (viewWorld) {
                    const Point o = layout.origin;
                    VwCompleteDraw(mine, w, vs, o.x, o.y, o.z, layout.viewableWidth, layout.viewableHeight);
                } else {
                    int sx = v.radarOrigin.x, sy = v.radarOrigin.y, sz = v.radarOrigin.z;
                    CompleteDraw(mine, w, sx, sy, sz, true, false);
                }
            };
            // Ours without the swap: a view ours draws in full (else the case says nothing).
            AdvMapView plain = v;
            drawOurs(plain);
            if (plain.undefined) {
                nmtest::Put32(player + 4, savedCurrent);
                continue;
            }
            const char* kKinds[8] = {"object", "object without shadow", "flat object", "hero classes",
                                     "player flags", "hero in a boat", "boat flags", "empty boat"};
            Tally& t = tallies[std::string(viewWorld ? "vw " : "") + kKinds[kind]];
            {
                Swap swap(myZero, refZero);
                uint8_t* adv = s.adv.data();
                if (kind <= 2) {
                    const size_t ti = objects.objects[object].templateIndex;
                    swap.OursDef(objects.templateDefs[ti]);
                    swap.Image(const_cast<uint8_t*>(imageDefs.begin) + 4 * ti);
                } else if (kind == 3) {
                    for (size_t i = 0; i < as.sprites.heroes.size(); ++i) {
                        swap.Ours(as.sprites.heroes[i]);
                        swap.Image(adv + 0x10c + 4 * i);
                    }
                } else if (kind == 4) {
                    for (size_t i = 0; i < as.sprites.flags.size(); ++i) {
                        swap.Ours(as.sprites.flags[i]);
                        swap.Image(adv + 0x16c + 4 * i);
                    }
                } else if (kind == 5 || kind == 7) {
                    for (size_t i = 0; i < 3; ++i) {
                        swap.Ours(as.sprites.boats[i]);
                        swap.Image(adv + 0x154 + 4 * i);
                        swap.Ours(as.sprites.froth[i]);
                        swap.Image(adv + 0x160 + 4 * i);
                    }
                } else {
                    for (size_t i = 0; i < 3; ++i)
                        for (size_t j = 0; j < 8; ++j) {
                            swap.Ours(as.sprites.boatFlags[i][j]);
                            swap.Image(adv + 0x18c + 4 * (8 * i + j));
                        }
                }
                ++t.cases;
                AdvMapView mine = v;
                drawOurs(mine);
                as.WriteView(v);
                const Point o = layout.origin;
                const uint32_t code = throwcatch::CallGuarded([&] {
                    if (viewWorld)
                        ref::CallThis<void>(zs::kVwCompleteDraw, static_cast<void*>(adv), int(o.x), int(o.y), int(o.z),
                                            layout.viewableWidth, layout.viewableHeight);
                    else
                        ref::CallThis<void>(advstand::g::kCompleteDraw, static_cast<void*>(adv), int(v.radarOrigin.x),
                                            int(v.radarOrigin.y), int(v.radarOrigin.z), 1, 0);
                });
                if (mine.undefined) ++t.oursUndefined; else ++t.oursDrew;
                if (code == kDivideByZero) {
                    ++t.divides;
                    ++t.eips[throwcatch::g_faultAt];
                    if (!mine.undefined) fail(name + ": " + kKinds[kind] + ": the image divided by zero, ours drew");
                } else if (code == 0) {
                    ++t.ranThrough;
                    if (mine.undefined) fail(name + ": " + kKinds[kind] + ": ours refused, the image drew");
                } else {
                    ++t.other;
                    fail(name + ": " + kKinds[kind] + ": the image's exception " + std::to_string(code));
                }
            }
            nmtest::Put32(player + 4, savedCurrent);
        }
    }
    s.st.cache.Release(myIcons);
    ref::CallThis<void>((*reinterpret_cast<uint32_t* const*>(refIcons))[1], refIcons);
    s.st.cache.Release(myZero);
    ref::CallThis<void>((*reinterpret_cast<uint32_t* const*>(refZero))[1], refZero);
    std::printf("  %d maps\n", mapsRun);
    int divides = 0;
    for (const auto& [what, t] : tallies) {
        std::printf("  %-22s cases %3d: divided by zero %3d, ran through %3d, other %d; ours undefined %d, drew %d; EIP",
                    what.c_str(), t.cases, t.divides, t.ranThrough, t.other, t.oursUndefined, t.oursDrew);
        for (const auto& [eip, n] : t.eips) std::printf(" %08x x%d", eip, n);
        std::printf("\n");
        divides += t.divides;
    }
    CHECK(divides > 0);
    CHECK_EQ(bad, 0);
}

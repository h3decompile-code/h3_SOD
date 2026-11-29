// Diff test of the force-feedback mouse (h3/av/force_feedback.h) against the image (GOG only): random runs of
// playImmEffect (no project, an old effect destroyed, creation failing, Start failing), TImmMouseEffect's constructor
// (the enclosure moved to the screen, the side flags), start / stop, its destructor, immMouseWindowMoved (the origin
// moved or not, every enclosure moved), and initImmMouse once its guard is set. The image's IFC20.dll imports and
// USER32 ClientToScreen are recorders over a fake device; the call logs (enclosures as creation indices; a window move
// visits the map in pointer order, so its calls are compared sorted), the origin, the effect and the map must agree.
// Not run in the stand: the throwing paths (initImmMouse's first try - Initialize fails without the hardware - and a
// failing CImmEnclosure::Initialize): the OS refuses the image's SEH handlers (difftest/throw_catch.h).
#include <windows.h>

#include <algorithm>
#include <cstring>
#include <map>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "difftest/ref_image.h"
#include "h3/av/force_feedback.h"
#include "test.h"

using namespace h3::av;

namespace {

constexpr uint32_t kInit = 0x4b6890, kWindowMoved = 0x4b6950, kPlayEffect = 0x4b69f0, kEffectCtor = 0x4b6dc0,
                   kEffectDtor = 0x4b6e40, kStart = 0x4b6f30, kStop = 0x4b6f50;
constexpr uint32_t kGuard = 0x696d58, kOrigin = 0x696d70, kWindow = 0x696d7c, kDevice = 0x696d80,
                   kProject = 0x696d84, kEffect = 0x696d88, kEntries = 0x696d60;

template <class T>
T& At(uint32_t a) {
    return *reinterpret_cast<T*>(uintptr_t(a));
}
std::string N(int64_t v) { return std::to_string(v); }

struct Side {
    std::mt19937 rng;
    std::vector<std::string> log;
    std::vector<uint32_t> enclosures;  // by creation
    int32_t screenX = 0, screenY = 0;  // ClientToScreen's offset
    int Index(uint32_t e) const {
        for (size_t i = enclosures.size(); i-- > 0;)  // the latest (the image's heap reuses addresses)
            if (enclosures[i] == e) return int(i);
        return -1;
    }
    int32_t Draw(int n) { return int32_t(rng() % uint32_t(n)); }
};
Side* g = nullptr;
void Log(const std::string& s) { g->log.push_back(s); }
std::string R(const int32_t* r) { return N(r[0]) + "," + N(r[1]) + "," + N(r[2]) + "," + N(r[3]); }

namespace fk {
void ClientToScreen(uint32_t w, int32_t& x, int32_t& y) {
    Log("client_to_screen " + N(w));
    x += g->screenX, y += g->screenY;
}
void Destroy(uint32_t p, uint32_t e) { Log("destroy_effect " + N(p) + " " + N(e)); }
uint32_t Create(uint32_t p, const char* name) {
    const uint32_t e = g->Draw(4) ? 0x5000 + uint32_t(g->Draw(50)) : 0;
    Log(std::string("create_effect ") + N(p) + " " + name + " -> " + N(e));
    return e;
}
int32_t StartEffect(uint32_t e, int32_t count) {
    const int32_t r = g->Draw(3) != 0;
    Log("start_effect " + N(e) + " " + N(count) + " -> " + N(r));
    return r;
}
int32_t EnclosureInit(uint32_t e, uint32_t device, const int32_t* rect, int32_t a, uint32_t b, uint32_t c, uint32_t sides) {
    Log("enclosure_init " + N(g->Index(e)) + " " + N(device) + " " + R(rect) + " " + N(a) + " " + N(b) + " " + N(c) + " " + N(sides));
    return 1;
}
void SetRect(uint32_t e, const int32_t* r) { Log("enclosure_set_rect " + N(g->Index(e)) + " " + R(r)); }
int32_t EnclosureStart(uint32_t e) {
    const int32_t r = g->Draw(2);
    Log("enclosure_start " + N(g->Index(e)) + " -> " + N(r));
    return r;
}
void EnclosureStop(uint32_t e) { Log("enclosure_stop " + N(g->Index(e))); }
void EnclosureDelete(uint32_t e) { Log("enclosure_delete " + N(g->Index(e))); }
}  // namespace fk

namespace img {
BOOL __stdcall ClientToScreen(HWND w, POINT* p) {
    int32_t x = p->x, y = p->y;
    fk::ClientToScreen(uint32_t(uintptr_t(w)), x, y);
    p->x = x, p->y = y;
    return TRUE;
}
void __fastcall Destroy(void* project, void*, void* effect) { fk::Destroy(uint32_t(uintptr_t(project)), uint32_t(uintptr_t(effect))); }
void* __fastcall Create(void* project, void*, const char* name, void* device, uint32_t flags) {
    if (device || flags) Log("create_effect arguments");
    return reinterpret_cast<void*>(uintptr_t(fk::Create(uint32_t(uintptr_t(project)), name)));
}
int32_t __fastcall StartEffect(void* effect, void*, int32_t count, uint32_t delay) {
    if (delay) Log("start_effect delay");
    return fk::StartEffect(uint32_t(uintptr_t(effect)), count);
}
void* __fastcall EnclosureCtor(void* self, void*) {
    g->enclosures.push_back(uint32_t(uintptr_t(self)));
    Log("enclosure_new " + N(g->Index(uint32_t(uintptr_t(self)))));
    return self;
}
int32_t __fastcall EnclosureInit(void* self, void*, uint32_t device, const RECT* r, int32_t a1, int32_t a2, uint32_t b1,
                                 uint32_t b2, uint32_t c1, uint32_t c2, uint32_t sides, int32_t z1, int32_t z2, uint32_t z3,
                                 uint32_t z4) {
    if (a1 != a2 || b1 != b2 || c1 != c2 || z1 || z2 || z3 || z4) Log("enclosure_init arguments");
    return fk::EnclosureInit(uint32_t(uintptr_t(self)), device, reinterpret_cast<const int32_t*>(&r->left), a1, b1, c1, sides);
}
int32_t __fastcall SetRect(void* self, void*, const RECT* r) {
    fk::SetRect(uint32_t(uintptr_t(self)), reinterpret_cast<const int32_t*>(&r->left));
    return 1;
}
int32_t __fastcall EnclosureStart(void* self, void*, uint32_t delay) {
    if (delay) Log("enclosure_start delay");
    return fk::EnclosureStart(uint32_t(uintptr_t(self)));
}
int32_t __fastcall EnclosureStop(void* self, void*) {
    fk::EnclosureStop(uint32_t(uintptr_t(self)));
    return 1;
}
void __fastcall EnclosureDtor(void* self, void*) { fk::EnclosureDelete(uint32_t(uintptr_t(self))); }
}  // namespace img

class OurApi : public ImmApi {
public:
    uint32_t next = 0x9000;
    void ClientToScreen(uint32_t w, int32_t& x, int32_t& y) override { fk::ClientToScreen(w, x, y); }
    void SetErrorHandling(uint32_t) override {}
    ImmHandle NewMouse() override { return 0; }
    int32_t MouseInitialize(ImmHandle, uint32_t, uint32_t, uint32_t) override { return 0; }
    void DeleteMouse(ImmHandle) override {}
    ImmHandle LoadShadowProject(ImmHandle) override { return 0; }
    void DestroyEffect(ImmHandle p, ImmHandle e) override { fk::Destroy(p, e); }
    ImmHandle CreateEffect(ImmHandle p, const char* name) override { return fk::Create(p, name); }
    int32_t StartEffect(ImmHandle e, int32_t c) override { return fk::StartEffect(e, c); }
    ImmHandle NewEnclosure() override {
        const uint32_t e = next++;
        g->enclosures.push_back(e);
        Log("enclosure_new " + N(g->Index(e)));
        return e;
    }
    int32_t EnclosureInitialize(ImmHandle e, ImmHandle d, const ImmRect& r, int32_t a, uint32_t b, uint32_t c, uint32_t s) override {
        return fk::EnclosureInit(e, d, &r.left, a, b, c, s);
    }
    void EnclosureSetRect(ImmHandle e, const ImmRect& r) override { fk::SetRect(e, &r.left); }
    int32_t EnclosureStart(ImmHandle e) override { return fk::EnclosureStart(e); }
    void EnclosureStop(ImmHandle e) override { fk::EnclosureStop(e); }
    void DeleteEnclosure(ImmHandle e) override { fk::EnclosureDelete(e); }
};

class IatSwap {
public:
    IatSwap(uint32_t at, const void* fn) : p_(reinterpret_cast<uint32_t*>(uintptr_t(at))) {
        DWORD old;
        VirtualProtect(p_, 4, PAGE_READWRITE, &old);
        saved_ = *p_;
        *p_ = uint32_t(uintptr_t(fn));
        VirtualProtect(p_, 4, old, &old);
    }
    ~IatSwap() {
        DWORD old;
        VirtualProtect(p_, 4, PAGE_READWRITE, &old);
        *p_ = saved_;
        VirtualProtect(p_, 4, old, &old);
    }
    IatSwap(const IatSwap&) = delete;
    IatSwap& operator=(const IatSwap&) = delete;

private:
    uint32_t* p_;
    uint32_t saved_;
};
class Saved {
public:
    Saved(uint32_t at, size_t n) : p_(reinterpret_cast<uint8_t*>(uintptr_t(at))), bytes_(p_, p_ + n) {}
    ~Saved() { std::memcpy(p_, bytes_.data(), bytes_.size()); }

private:
    uint8_t* p_;
    std::vector<uint8_t> bytes_;
};

// The image's map (an MSVC6 std::map<CImmEnclosure*, RECT>: +4 the head node, whose parent is the root; a node
// {left, parent, right, key, RECT, color}; the shared nil node is the root of the empty map) in key order.
uint32_t g_nil = 0;
void Walk(uint32_t n, std::vector<std::pair<uint32_t, ImmRect>>& out, int depth) {
    if (!n || n == g_nil || depth > 64) return;
    Walk(At<uint32_t>(n), out, depth + 1);
    ImmRect r;
    std::memcpy(&r, reinterpret_cast<void*>(uintptr_t(n + 0x10)), 16);
    out.push_back({At<uint32_t>(n + 0xc), r});
    Walk(At<uint32_t>(n + 8), out, depth + 1);
}
std::vector<std::pair<uint32_t, ImmRect>> ImageEntries() {
    std::vector<std::pair<uint32_t, ImmRect>> out;
    const uint32_t head = At<uint32_t>(kEntries + 4);
    if (head) Walk(At<uint32_t>(head + 4), out, 0);
    return out;
}

}  // namespace

TEST(Diff_ForceFeedback) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    int bad = 0;
    auto fail = [&](const std::string& what) {
        if (bad++ < 10) test::Fail(__FILE__, __LINE__, what);
    };
    std::vector<std::unique_ptr<IatSwap>> iat;
    const std::pair<uint32_t, const void*> slots[] = {
        {0x63a2a0, reinterpret_cast<const void*>(&img::ClientToScreen)},
        {0x63a07c, reinterpret_cast<const void*>(&img::Destroy)},
        {0x63a078, reinterpret_cast<const void*>(&img::Create)},
        {0x63a074, reinterpret_cast<const void*>(&img::StartEffect)},
        {0x63a09c, reinterpret_cast<const void*>(&img::EnclosureCtor)},
        {0x63a098, reinterpret_cast<const void*>(&img::EnclosureInit)},
        {0x63a070, reinterpret_cast<const void*>(&img::SetRect)},
        {0x63a080, reinterpret_cast<const void*>(&img::EnclosureStart)},
        {0x63a084, reinterpret_cast<const void*>(&img::EnclosureStop)},
        {0x63a0a0, reinterpret_cast<const void*>(&img::EnclosureDtor)},
    };
    for (const auto& s : slots) iat.push_back(std::make_unique<IatSwap>(s.first, s.second));
    Saved saved[] = {{kGuard, 1}, {kOrigin, 8}, {kWindow, 4}, {kDevice, 4}, {kProject, 4}, {kEffect, 4}};
    (void)saved;
    // The map's C++ initializer (GOG 0x4b61b0: constructed, its destructor registered) when the stand's start-up has
    // not run it.
    if (!At<uint32_t>(kEntries + 4)) ref::CallCdecl<void>(0x4b61b0);
    if (!At<uint32_t>(kEntries + 4)) SKIP("the image's enclosure map is not constructed");
    if (At<uint32_t>(kEntries + 0xc)) SKIP("the image's enclosure map is not empty");
    g_nil = At<uint32_t>(At<uint32_t>(kEntries + 4) + 4);

    std::mt19937 rng(4106);
    auto r = [&](int n) { return int(rng() % uint32_t(n)); };
    static const char* const kNames[] = {"GuiPop", "Fireball", "Lightning", "", "Armageddon"};
    int runs = 0, steps = 0, moves = 0;
    for (int run = 0; run < 60 && bad < 10; ++run) {
        ++runs;
        Side image, ours;
        const uint32_t seed = rng();
        image.rng.seed(seed), ours.rng.seed(seed);
        ImmState state;
        state.constructed = true;
        state.window = 0x1000 + uint32_t(r(100));
        state.originX = r(300), state.originY = r(300);
        state.device = r(2) ? 0x7700 : 0;
        state.project = r(4) ? 0x7800 : 0;
        state.effect = r(2) ? 0x5001 : 0;
        At<uint8_t>(kGuard) |= 1;
        At<uint32_t>(kWindow) = state.window;
        At<int32_t>(kOrigin) = state.originX, At<int32_t>(kOrigin + 4) = state.originY;
        At<uint32_t>(kDevice) = state.device, At<uint32_t>(kProject) = state.project, At<uint32_t>(kEffect) = state.effect;
        OurApi api;
        ForceFeedback ff(state, api);
        std::vector<std::unique_ptr<uint8_t[]>> imageEffects;  // TImmMouseEffect objects (8 bytes)
        std::vector<ImmMouseEffect> ourEffects;
        auto side = [&](bool isImage, auto&& fn) {
            g = isImage ? &image : &ours;
            fn();
            g = nullptr;
        };
        for (int step = 0; step < 30 && bad < 10; ++step) {
            ++steps;
            const int op = r(7);
            std::string what;
            bool sortLogs = false;
            switch (op) {
            case 0: {
                what = "playImmEffect";
                const char* name = kNames[r(5)];
                const int count = r(3);
                if (r(5) == 0) {
                    state.project = state.project ? 0 : 0x7800;
                    At<uint32_t>(kProject) = state.project;
                }
                uint8_t a = 0, b = 0;
                side(true, [&] { a = ref::CallFast<uint8_t>(kPlayEffect, name, count); });
                side(false, [&] { b = ff.PlayEffect(name, count); });
                if (a != b) fail("playImmEffect result");
                break;
            }
            case 1:
            case 2: {
                what = "TImmMouseEffect";
                const int32_t rect[4] = {r(100), r(100), 100 + r(700), 100 + r(500)};
                const int32_t a = r(20000);
                const uint32_t b = uint32_t(r(64)), c = uint32_t(r(20000));
                const uint8_t d = uint8_t(r(2)), e = uint8_t(r(2));
                side(true, [&] {
                    imageEffects.push_back(std::make_unique<uint8_t[]>(8));
                    ref::CallThis<void*>(kEffectCtor, static_cast<void*>(imageEffects.back().get()), &rect[0], a, b, c,
                                         uint32_t(d), uint32_t(e));
                });
                side(false, [&] {
                    ourEffects.push_back(ff.CreateMouseEffect(ImmRect{rect[0], rect[1], rect[2], rect[3]}, a, b, c, d, e));
                });
                break;
            }
            case 3: {
                if (imageEffects.empty()) continue;
                const size_t i = size_t(r(int(imageEffects.size())));
                const bool start = r(2);
                what = start ? "start" : "stop";
                uint8_t a = 0, b = 0;
                side(true, [&] {
                    if (start)
                        a = ref::CallThis<uint8_t>(kStart, static_cast<void*>(imageEffects[i].get()));
                    else
                        ref::CallThis<void>(kStop, static_cast<void*>(imageEffects[i].get()));
                });
                side(false, [&] {
                    if (start)
                        b = ff.StartEnclosure(ourEffects[i]);
                    else
                        ff.StopEnclosure(ourEffects[i]);
                });
                if (a != b) fail("start result");
                break;
            }
            case 4: {
                if (imageEffects.empty()) continue;
                what = "~TImmMouseEffect";
                const size_t i = size_t(r(int(imageEffects.size())));
                side(true, [&] { ref::CallThis<void>(kEffectDtor, static_cast<void*>(imageEffects[i].get())); });
                side(false, [&] { ff.DestroyMouseEffect(ourEffects[i]); });
                imageEffects.erase(imageEffects.begin() + std::ptrdiff_t(i));
                ourEffects.erase(ourEffects.begin() + std::ptrdiff_t(i));
                break;
            }
            case 5: {
                what = "immMouseWindowMoved";
                const int32_t dx = r(3) ? r(200) - 100 : 0, dy = r(3) ? r(200) - 100 : 0;
                image.screenX = ours.screenX = state.originX + dx;
                image.screenY = ours.screenY = state.originY + dy;
                side(true, [&] { ref::CallCdecl<void>(kWindowMoved); });
                side(false, [&] { ff.WindowMoved(); });
                sortLogs = true;
                ++moves;
                break;
            }
            case 6: {
                what = "initImmMouse (guard set)";
                uint8_t a = 0, b = 0;
                side(true, [&] { a = ref::CallFast<uint8_t>(kInit, 0x400000u, state.window); });
                side(false, [&] { b = ff.InitImmMouse(0x400000u, state.window); });
                if (a != b) fail("initImmMouse result");
                break;
            }
            }
            if (sortLogs) {
                std::sort(image.log.begin(), image.log.end());
                std::sort(ours.log.begin(), ours.log.end());
            }
            if (image.log != ours.log) {
                size_t i = 0;
                while (i < image.log.size() && i < ours.log.size() && image.log[i] == ours.log[i]) ++i;
                fail("run " + N(run) + " " + what + ": log differs at " + N(i) + ": image '" +
                     (i < image.log.size() ? image.log[i] : "<end>") + "', port '" + (i < ours.log.size() ? ours.log[i] : "<end>") + "'");
                break;
            }
            image.log.clear(), ours.log.clear();
            if (At<int32_t>(kOrigin) != state.originX || At<int32_t>(kOrigin + 4) != state.originY ||
                At<uint32_t>(kEffect) != state.effect) {
                fail("run " + N(run) + " " + what + ": globals");
                break;
            }
            // The maps: the same enclosures (by creation index) with the same rectangles.
            std::vector<std::pair<int, std::string>> a, b;
            for (const auto& [e, rc] : ImageEntries()) a.push_back({image.Index(e), R(&rc.left)});
            for (const auto& [e, rc] : state.enclosures) b.push_back({ours.Index(e), R(&rc.left)});
            std::sort(a.begin(), a.end()), std::sort(b.begin(), b.end());
            if (a != b) {
                fail("run " + N(run) + " " + what + ": enclosure map (" + N(int64_t(a.size())) + " vs " + N(int64_t(b.size())) + ")");
                break;
            }
        }
        // The effects left: destroyed on both sides (the image's map must end empty).
        for (size_t i = 0; i < imageEffects.size(); ++i) {
            side(true, [&] { ref::CallThis<void>(kEffectDtor, static_cast<void*>(imageEffects[i].get())); });
            side(false, [&] { ff.DestroyMouseEffect(ourEffects[i]); });
        }
        if (!ImageEntries().empty()) fail("run " + N(run) + ": the image's map is not empty");
    }
    std::printf("    Diff_ForceFeedback: %d runs, %d steps, %d window moves\n", runs, steps, moves);
}

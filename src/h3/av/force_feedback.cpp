// The force-feedback mouse (force_feedback.h). homm3-decomp forcefeedback.cpp; GOG addresses.
#include "h3/av/force_feedback.h"

namespace h3::av {

// initImmMouse GOG 0x4b6890 over t_initializer::t_initializer GOG 0x4b6260: the window and its client origin, the
// IFC error flag, a new CImmMouse initialized for the window (mode 4); the shadow project loaded; device and project
// kept. A failure (t_initialize_failure, caught here) deletes the mouse.
// not ported: the static's destructor GOG 0x4b6910 (at exit the project closed and deleted, the device deleted) - the
// host's.
// The catch funclet GOG 0x4b65fb (the project read from the bitmap LODs) is the host's LoadShadowProject.
uint8_t ForceFeedback::InitImmMouse(uint32_t instance, uint32_t window) {
    if (s_.constructed) return 1;
    s_.constructed = true;
    s_.window = window;
    s_.originX = 0;
    s_.originY = 0;
    api_.ClientToScreen(window, s_.originX, s_.originY);
    api_.SetErrorHandling(1);
    const ImmHandle mouse = api_.NewMouse();
    if (!api_.MouseInitialize(mouse, instance, window, 4)) {
        api_.DeleteMouse(mouse);
        return 0;
    }
    const ImmHandle project = api_.LoadShadowProject(mouse);
    if (!project) {
        api_.DeleteMouse(mouse);
        return 0;
    }
    s_.device = mouse;
    s_.project = project;
    return 1;
}

// immMouseWindowMoved GOG 0x4b6950: the client area moved: the origin updated and every enclosure moved with it (in
// the map's order).
void ForceFeedback::WindowMoved() {
    int32_t x = 0, y = 0;
    api_.ClientToScreen(s_.window, x, y);
    const int32_t dx = x - s_.originX, dy = y - s_.originY;
    if (dx == 0 && dy == 0) return;
    s_.originX = x;
    s_.originY = y;
    for (auto& [enclosure, rect] : s_.enclosures) {
        // OffsetRect
        rect.left += dx, rect.right += dx, rect.top += dy, rect.bottom += dy;
        api_.EnclosureSetRect(enclosure, rect);
    }
}

// playImmEffect GOG 0x4b69f0: with a project, the previous effect destroyed and the named one created and started.
uint8_t ForceFeedback::PlayEffect(const char* name, int32_t count) {
    if (!s_.project) return 0;
    if (s_.effect) api_.DestroyEffect(s_.project, s_.effect);
    s_.effect = api_.CreateEffect(s_.project, name);
    return s_.effect && api_.StartEffect(s_.effect, count) ? 1 : 0;
}

// TImmMouseEffect::TImmMouseEffect GOG 0x4b6dc0 / t_enclosure::t_enclosure GOG 0x4b6a50: a new enclosure on the
// window-relative rectangle moved to the screen; d and e pick the sides (0x66 / 0x99). A failed Initialize throws
// t_create_failure in the original (to the caller; the enclosure deleted): created = false here.
ImmMouseEffect ForceFeedback::CreateMouseEffect(const ImmRect& rect, int32_t a, uint32_t b, uint32_t c, uint8_t d,
                                                uint8_t e) {
    ImmMouseEffect m;
    m.enclosure = api_.NewEnclosure();
    ImmRect bounds = rect;
    bounds.left += s_.originX, bounds.right += s_.originX, bounds.top += s_.originY, bounds.bottom += s_.originY;
    const uint32_t sides = (d ? 0x66u : 0u) | (e ? 0x99u : 0u);
    if (!api_.EnclosureInitialize(m.enclosure, s_.device, bounds, a, b, c, sides)) {
        api_.DeleteEnclosure(m.enclosure);
        m.enclosure = 0;
        return m;
    }
    s_.enclosures.emplace(m.enclosure, bounds);
    m.created = true;
    return m;
}

// TImmMouseEffect::~TImmMouseEffect GOG 0x4b6e40: the enclosure out of the map and deleted.
void ForceFeedback::DestroyMouseEffect(ImmMouseEffect& m) {
    if (!m.created) return;
    s_.enclosures.erase(m.enclosure);
    api_.DeleteEnclosure(m.enclosure);
    m = {};
}

// TImmMouseEffect::start GOG 0x4b6f30 / stop GOG 0x4b6f50.
uint8_t ForceFeedback::StartEnclosure(const ImmMouseEffect& m) { return api_.EnclosureStart(m.enclosure) != 0 ? 1 : 0; }
void ForceFeedback::StopEnclosure(const ImmMouseEffect& m) { api_.EnclosureStop(m.enclosure); }

}  // namespace h3::av

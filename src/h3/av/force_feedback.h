#pragma once
// The Immersion force-feedback mouse (homm3-decomp forcefeedback.cpp; GOG addresses): the one-time device and
// project set-up at start-up, the spell / town effects by name, and the enclosure effects (screen rectangles that
// resist the pointer) kept in window coordinates while the window moves.
//
// The device is reached through the game's IFC20.dll (Immersion Foundation Classes); without the hardware its
// CImmMouse::Initialize fails and every effect is a no-op - the usual case. The calls are reproduced 1:1 through
// ImmApi; the feel itself is the host's. Diff-tested by Diff_ForceFeedback.
#include <cstdint>
#include <map>
#include <string>

namespace h3::av {

using ImmHandle = uint32_t;  // CImmMouse* / CImmProject* / CImmCompoundEffect* / CImmEnclosure* (0 = none)

struct ImmRect {
    int32_t left = 0, top = 0, right = 0, bottom = 0;
};

class ImmApi {
public:
    virtual ~ImmApi() = default;
    virtual void ClientToScreen(uint32_t window, int32_t& x, int32_t& y) = 0;  // USER32 ClientToScreen
    virtual void SetErrorHandling(uint32_t flags) = 0;      // CIFCErrors::SetErrorHandling (a static flag)
    virtual ImmHandle NewMouse() = 0;                       // new CImmMouse
    virtual int32_t MouseInitialize(ImmHandle mouse, uint32_t instance, uint32_t window, uint32_t flags) = 0;
    virtual void DeleteMouse(ImmHandle mouse) = 0;          // its virtual destructor
    // The shadow project H3Shad.ifr (data\H3Shad.ifr, else the bitmap LODs' entry: PointToBitmapResource,
    // GetBitmapResourceSize, ReadFromBitmapResource) loaded into a new CImmProject on the device
    // (LoadProjectFromMemory); 0 when the file is in neither place or the project does not load (the project then
    // deleted).
    virtual ImmHandle LoadShadowProject(ImmHandle device) = 0;
    virtual void DestroyEffect(ImmHandle project, ImmHandle effect) = 0;                 // CImmProject::DestroyEffect
    virtual ImmHandle CreateEffect(ImmHandle project, const char* name) = 0;             // CreateEffect(name, 0, 0)
    virtual int32_t StartEffect(ImmHandle effect, int32_t count) = 0;                    // CImmCompoundEffect::Start(count, 0)
    virtual ImmHandle NewEnclosure() = 0;                                                // new CImmEnclosure
    // CImmEnclosure::Initialize(device, rect, a, a, b, b, c, c, sides, 0, 0, 0, 0).
    virtual int32_t EnclosureInitialize(ImmHandle e, ImmHandle device, const ImmRect& r, int32_t a, uint32_t b, uint32_t c,
                                        uint32_t sides) = 0;
    virtual void EnclosureSetRect(ImmHandle e, const ImmRect& r) = 0;
    virtual int32_t EnclosureStart(ImmHandle e) = 0;  // Start(0)
    virtual void EnclosureStop(ImmHandle e) = 0;
    virtual void DeleteEnclosure(ImmHandle e) = 0;    // its virtual destructor
};

// forcefeedback.obj's globals.
struct ImmState {
    bool constructed = false;  // initImmMouse's static guard bit (0x696d58): set before the first try, kept on failure
    int32_t originX = 0, originY = 0;  // g_immWindowOrigin 0x696d70: the client area's screen position
    uint32_t window = 0;               // g_immWindow 0x696d7c
    ImmHandle device = 0, project = 0, effect = 0;  // 0x696d80, 0x696d84, 0x696d88
    std::map<ImmHandle, ImmRect> enclosures;        // g_immEffectEntries 0x696d60 (screen rectangles)
};

// TImmMouseEffect: the enclosure an effect owns (0 when the allocation failed).
struct ImmMouseEffect {
    ImmHandle enclosure = 0;
    bool created = false;  // false: CImmEnclosure::Initialize failed (the original throws t_create_failure)
};

class ForceFeedback {
public:
    ForceFeedback(ImmState& s, ImmApi& api) : s_(s), api_(api) {}

    // initImmMouse GOG 0x4b6890 with t_initializer::t_initializer GOG 0x4b6260: once, the window's origin, the
    // device initialized and the shadow project loaded (any failure: 0, the device deleted). The guard is set before
    // the first try, so every later call answers 1 whether it worked or not.
    uint8_t InitImmMouse(uint32_t instance, uint32_t window);
    void WindowMoved();                                        // immMouseWindowMoved GOG 0x4b6950
    uint8_t PlayEffect(const char* name, int32_t count);       // playImmEffect GOG 0x4b69f0
    // TImmMouseEffect::TImmMouseEffect GOG 0x4b6dc0 with force_feedback::t_enclosure::t_enclosure GOG 0x4b6a50.
    ImmMouseEffect CreateMouseEffect(const ImmRect& rect, int32_t a, uint32_t b, uint32_t c, uint8_t d, uint8_t e);
    void DestroyMouseEffect(ImmMouseEffect& m);                // TImmMouseEffect::~TImmMouseEffect GOG 0x4b6e40
    uint8_t StartEnclosure(const ImmMouseEffect& m);                    // TImmMouseEffect::start GOG 0x4b6f30
    void StopEnclosure(const ImmMouseEffect& m);                        // TImmMouseEffect::stop GOG 0x4b6f50

private:
    ImmState& s_;
    ImmApi& api_;
};

}  // namespace h3::av

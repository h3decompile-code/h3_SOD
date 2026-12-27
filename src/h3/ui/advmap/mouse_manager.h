#pragma once
// The mouse manager: the game's software pointer over DirectDraw (homm3-decomp mousemgr.cpp; GOG addresses).
//   mouseManager (0x78 bytes + the critical section): constructor 0x50cb50, open 0x50cbf0, close 0x50cc40, reset
//   0x50cc80, setPointer 0x50cca0, update 0x50cd90 (saveAndDraw, restoreUnderlying and getPointerPosition inlined),
//   mouseCoords 0x50d500, hidePointer 0x50d540, showPointer 0x50d5b0, checkUpdate 0x50d680 (its two timers 0x69ca18 /
//   0x69ca1c behind the guard 0x69ca20), loadFrame 0x50d8b0, showSystemCursor 0x50da20; the latches
//   g_mouseSetPointerBusy 0x69ca21 and g_mouseInUpdate 0x69ca22; the hot spots g_mouseHotSpots 0x67ff50 (5 sets of 144
//   points); ddBlit 0x6001d0 (the blit with the surface-lost retries; one clock read before the first try).
//
// The four DirectDraw surfaces (the primary, the 64 x 64 pointer surface with its cyan colour key, the 64 x 64 save
// surface, the 128 x 128 scratch surface), the window's position on the screen, the system pointer and the thread test
// are the display's (MouseDisplay). The critical section only orders threads: the port runs on one.
// not ported: ddBlit's ddsd GOG 0x6006e0 (DirectDraw's error report, only on a DDERR result) and its GameTime::get
// GOG 0x4f82e0 (the surface-lost retries' clock read; no state) - the display's.
#include <array>
#include <cstdint>

#include "h3/ui/window.h"

namespace h3::ui::advmap {

struct MouseRect {
    int left = 0, top = 0, right = 0, bottom = 0;
    bool Empty() const { return right <= left || bottom <= top; }  // IsRectEmpty
    void Offset(int dx, int dy) { left += dx, right += dx, top += dy, bottom += dy; }
    bool operator==(const MouseRect& o) const {
        return left == o.left && top == o.top && right == o.right && bottom == o.bottom;
    }
};

enum MouseSurface : int { kPrimarySurface = 0, kPointerSurface = 1, kSaveSurface = 2, kScratchSurface = 3 };

class MouseDisplay {
public:
    virtual ~MouseDisplay() = default;
    virtual uint32_t Time() = 0;  // GameTime::get (timeGetTime)
    // IDirectDrawSurface::Blt(dstRect, src, srcRect, DDBLT_WAIT | (keySrc ? DDBLT_KEYSRC : 0)).
    virtual void Blit(MouseSurface dst, const MouseRect& dstRect, MouseSurface src, const MouseRect& srcRect,
                      bool keySrc) = 0;
    // The pointer surface filled with a colour (Blt with DDBLT_COLORFILL), locked as a bitmap (nullptr: the lock
    // failed) and unlocked.
    virtual void Fill(MouseSurface s, uint32_t color) = 0;
    virtual Bitmap16* Lock(MouseSurface s) = 0;
    virtual void Unlock(MouseSurface s) = 0;
    virtual void PrimarySize(int& width, int& height) = 0;  // the primary's GetSurfaceDesc
    virtual void CursorPos(int& x, int& y) = 0;              // GetCursorPos
    virtual void ScreenToClient(int& x, int& y) = 0;
    virtual void ClientOrigin(int& x, int& y) = 0;           // ClientToScreen of (0, 0)
    virtual bool Iconic() = 0;                               // IsIconic(g_hwndApp)
    virtual void ShowCursor(bool show) = 0;
    virtual bool OwnThread() = 0;  // GetWindowThreadProcessId(g_hwndApp) == GetCurrentThreadId()
    // ResourceManager::GetSprite and the sprite's dispose.
    virtual res::Def* GetSprite(const char* name) = 0;
    virtual void Dispose(res::Def* sprite) = 0;
    // The pixel format's green and blue masks (wingraph's DDPIXELFORMAT): rgBto16(0, 255, 255) is the colour key.
    uint32_t greenMask = 0x07e0, blueMask = 0x001f;
};

class MouseManager {
public:
    enum Set : int { kSameSet = -1, kDefaultSet = 0, kAdventureSet = 1, kCombatSet = 2, kSpellSet = 3, kArtifactSet = 4 };
    // The pointer sets' DEFs (g_pointerSetSprites 0x67ff38).
    static const char* const kSetSprites[5];

    MouseManager(Ui& ui, MouseDisplay& display, const std::array<std::array<int32_t, 2>, 5 * 144>& hotSpots);
    int Open(int newPriority);
    void Close();
    void Reset();
    void SetPointer(int newFrame, int newSet);
    void Update(bool forceIt);
    void MouseCoords(int& x, int& y);
    void HidePointer();
    void ShowPointer(bool force);
    void CheckUpdate();
    void LoadFrame(int newFrame);
    void ShowSystemCursor(bool showIt);
    bool IsVisible() const { return hideCount == 0; }

    Ui& ui;
    MouseDisplay& display;
    const std::array<std::array<int32_t, 2>, 5 * 144>& hotSpots;
    int id = 0, priority = 0;         // +0x0c, +0x10
    int status = 0;                   // +0x34
    int noChangePointer = 0;          // +0x38
    MouseRect savedRect;              // +0x3c
    int set = -1;                     // +0x4c
    int frame = -1;                   // +0x50
    res::Def* sprite = nullptr;       // +0x54
    int imageX = 0, imageY = 0;       // +0x58, +0x5c
    int disableCount = 0;             // +0x60
    uint8_t systemPointerIsOn = 0;    // +0x64
    int hideCount = 1;                // +0x68
    int currentX = 0, currentY = 0;   // +0x6c, +0x70
    int busy = 0;                     // +0x74
    // The module's statics.
    uint8_t setPointerBusy = 0;       // 0x69ca21
    uint8_t inUpdate = 0;             // 0x69ca22
    uint8_t timersGuard = 0;          // 0x69ca20
    uint32_t updateTime = 0;          // 0x69ca18
    uint32_t animateTime = 0;         // 0x69ca1c
    // Set when the original reads past its tables (a hot spot of frame -1 or past the set, no frames to animate).
    int undefined = 0;

private:
    void GetPointerPosition();
    bool HotSpot(int& x, int& y);
    void Blit(MouseSurface dst, const MouseRect& dstRect, MouseSurface src, const MouseRect& srcRect, bool keySrc);
    void SaveAndDraw(MouseSurface dst, MouseSurface save, const MouseRect& dstRect, int x, int y);
    void RestoreUnderlying(MouseSurface surface, const MouseRect& dstRect);
};

}  // namespace h3::ui::advmap

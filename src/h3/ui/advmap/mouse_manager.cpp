#include "h3/ui/advmap/mouse_manager.h"

#include <algorithm>

#include "h3/ui/sprite.h"

namespace h3::ui::advmap {

const char* const MouseManager::kSetSprites[5] = {"crdeflt.DEF", "cradvntr.DEF", "crcombat.DEF", "crspell.DEF",
                                                  "artifact.DEF"};

// mouseManager::mouseManager GOG 0x50cb50
MouseManager::MouseManager(Ui& u, MouseDisplay& d, const std::array<std::array<int32_t, 2>, 5 * 144>& h)
    : ui(u), display(d), hotSpots(h) {}

int MouseManager::Open(int newPriority) {
    noChangePointer = 0;
    Reset();
    display.ShowCursor(false);
    systemPointerIsOn = 0;
    id = 0x40;
    priority = newPriority;
    status = 1;
    return 0;
}

void MouseManager::Close() {
    if (status != 1) return;
    const uint8_t wasHidden = systemPointerIsOn;
    status = 0;
    if (!wasHidden) {
        display.ShowCursor(true);
        systemPointerIsOn = 1;
    }
    if (sprite) display.Dispose(sprite);
    sprite = nullptr;
}

void MouseManager::Reset() {
    savedRect = MouseRect{};
    imageX = imageY = 0;
    currentX = currentY = 0;
}

void MouseManager::SetPointer(int newFrame, int newSet) {
    if (status != 1) return;
    if (noChangePointer != 0) return;
    if (setPointerBusy) return;
    setPointerBusy = 1;
    busy++;
    if (newSet != kSameSet && newSet != set) {
        set = newSet;
        if (sprite) display.Dispose(sprite);
        if (set < 0 || set > 4) {  // the sprite table past its end
            ++undefined;
            sprite = nullptr;
        } else {
            sprite = display.GetSprite(kSetSprites[set]);
        }
        frame = -1;
    }
    if (newFrame >= 0 && newFrame != frame) {
        LoadFrame(set == kSpellSet ? 0 : newFrame);
        Update(true);
    }
    busy--;
    setPointerBusy = 0;
}

bool MouseManager::HotSpot(int& x, int& y) {
    const int index = set * 144 + frame;
    if (index < 0 || index >= int(hotSpots.size())) {
        ++undefined;
        x = y = 0;
        return false;
    }
    x = hotSpots[size_t(index)][0];
    y = hotSpots[size_t(index)][1];
    return true;
}

void MouseManager::Blit(MouseSurface dst, const MouseRect& dstRect, MouseSurface src, const MouseRect& srcRect,
                        bool keySrc) {
    // ddBlit: nothing for an empty source; the clock read before the first try.
    // not ported: ddRestoreFrontBuffer GOG 0x6003c0 and ddRestoreSurfaces GOG 0x6013a0 - DirectDraw's lost-surface
    // recovery (DDERR_SURFACELOST / DDERR_WRONGMODE): the display's surfaces are never lost (platform).
    if (srcRect.Empty()) return;
    display.Time();
    display.Blit(dst, dstRect, src, srcRect, keySrc);
}

void MouseManager::SaveAndDraw(MouseSurface dst, MouseSurface save, const MouseRect& dstRect, int x, int y) {
    if (dstRect.Empty()) return;
    const MouseRect saveRect{0, 0, dstRect.right - dstRect.left, dstRect.bottom - dstRect.top};
    MouseRect sourceRect = saveRect;
    sourceRect.Offset(dstRect.left - x, dstRect.top - y);
    Blit(save, saveRect, dst, dstRect, false);
    if (hideCount == 0) Blit(dst, dstRect, kPointerSurface, sourceRect, true);
}

void MouseManager::RestoreUnderlying(MouseSurface surface, const MouseRect& dstRect) {
    if (dstRect.Empty()) return;
    const MouseRect sourceRect{0, 0, dstRect.right - dstRect.left, dstRect.bottom - dstRect.top};
    Blit(surface, dstRect, kSaveSurface, sourceRect, false);
}

void MouseManager::GetPointerPosition() {
    int x, y;
    MouseCoords(x, y);
    currentX = x;
    currentY = y;
}

void MouseManager::MouseCoords(int& x, int& y) {
    int cx, cy;
    display.CursorPos(cx, cy);
    cx &= ~1;
    display.ScreenToClient(cx, cy);
    x = cx;
    y = cy;
}

void MouseManager::Update(bool forceIt) {
    if (inUpdate) return;
    inUpdate = 1;
    if (!forceIt) GetPointerPosition();
    if (hideCount > 0 && !forceIt) {
        inUpdate = 0;
        return;
    }
    if (disableCount > 0) {
        inUpdate = 0;
        return;
    }
    busy++;
    int hx, hy;
    HotSpot(hx, hy);
    if (!forceIt && imageX == currentX - hx && imageY == currentY - hy) {
        inUpdate = 0;
        busy--;
        return;
    }
    imageX = currentX - hx;
    imageY = currentY - hy;
    MouseRect newRect;
    newRect.left = imageX;
    newRect.top = imageY;
    if (!sprite) {  // the original reads the size of a null sprite
        ++undefined;
        inUpdate = 0;
        busy--;
        return;
    }
    newRect.right = imageX + int(sprite->width);
    newRect.bottom = imageY + int(sprite->height);
    if (newRect.left < 0) newRect.left = 0;
    if (newRect.top < 0) newRect.top = 0;
    if (newRect.right > Layout().w) newRect.right = Layout().w;
    if (newRect.bottom > Layout().h) newRect.bottom = Layout().h;

    int surfaceWidth = 0, surfaceHeight = 0;
    if (newRect.left >= savedRect.right || newRect.right <= savedRect.left || newRect.top >= savedRect.bottom ||
        newRect.bottom <= savedRect.top) {
        MouseRect frontRect = newRect;
        int ox = 0, oy = 0;
        display.ClientOrigin(ox, oy);
        frontRect.Offset(ox, oy);
        display.PrimarySize(surfaceWidth, surfaceHeight);
        if (frontRect.left < 0) frontRect.left = 0;
        if (frontRect.right > surfaceWidth) frontRect.right = surfaceWidth;
        if (frontRect.top < 0) frontRect.top = 0;
        if (frontRect.bottom > surfaceHeight) frontRect.bottom = surfaceHeight;
        newRect = frontRect;
        newRect.Offset(-ox, -oy);
        SaveAndDraw(kPrimarySurface, kScratchSurface, frontRect, imageX + ox, imageY + oy);
        savedRect.Offset(ox, oy);
        if (savedRect.left < 0) savedRect.left = 0;
        if (savedRect.right > surfaceWidth) savedRect.right = surfaceWidth;
        if (savedRect.top < 0) savedRect.top = 0;
        if (savedRect.bottom > surfaceHeight) savedRect.bottom = surfaceHeight;
        RestoreUnderlying(kPrimarySurface, savedRect);
        const MouseRect copyRect{0, 0, newRect.right - newRect.left, newRect.bottom - newRect.top};
        Blit(kSaveSurface, copyRect, kScratchSurface, copyRect, false);
        savedRect = newRect;
    } else {
        // USER32 UnionRect (0x50cf8d): an empty rectangle (no width or no height) takes no part - the other one is the
        // result, both empty give an empty one. The saved rectangle can be empty here (clipped to nothing at the
        // primary surface's edge) and still pass the overlap test.
        const bool newEmpty = newRect.right <= newRect.left || newRect.bottom <= newRect.top;
        const bool savedEmpty = savedRect.right <= savedRect.left || savedRect.bottom <= savedRect.top;
        MouseRect frontWorkRect{std::min(newRect.left, savedRect.left), std::min(newRect.top, savedRect.top),
                                std::max(newRect.right, savedRect.right), std::max(newRect.bottom, savedRect.bottom)};
        if (newEmpty && savedEmpty) frontWorkRect = MouseRect{0, 0, 0, 0};
        else if (newEmpty) frontWorkRect = savedRect;
        else if (savedEmpty) frontWorkRect = newRect;
        int ox = 0, oy = 0;
        display.ClientOrigin(ox, oy);
        frontWorkRect.Offset(ox, oy);
        display.PrimarySize(surfaceWidth, surfaceHeight);
        if (frontWorkRect.left < 0) frontWorkRect.left = 0;
        if (frontWorkRect.right > surfaceWidth) frontWorkRect.right = surfaceWidth;
        if (frontWorkRect.top < 0) frontWorkRect.top = 0;
        if (frontWorkRect.bottom > surfaceHeight) frontWorkRect.bottom = surfaceHeight;
        MouseRect workRect = frontWorkRect;
        workRect.Offset(-ox, -oy);
        const MouseRect dstRect{0, 0, frontWorkRect.right - frontWorkRect.left,
                                frontWorkRect.bottom - frontWorkRect.top};
        Blit(kScratchSurface, dstRect, kPrimarySurface, frontWorkRect, false);
        MouseRect oldRect = savedRect;
        oldRect.Offset(-workRect.left, -workRect.top);
        RestoreUnderlying(kScratchSurface, oldRect);
        if (newRect.left < -ox) newRect.left = -ox;
        if (newRect.right > surfaceWidth - ox) newRect.right = surfaceWidth - ox;
        if (newRect.top < -oy) newRect.top = -oy;
        if (newRect.bottom > surfaceHeight - oy) newRect.bottom = surfaceHeight - oy;
        savedRect = newRect;
        newRect.Offset(-workRect.left, -workRect.top);
        SaveAndDraw(kScratchSurface, kSaveSurface, newRect, imageX - workRect.left, imageY - workRect.top);
        const MouseRect srcRect{0, 0, frontWorkRect.right - frontWorkRect.left, frontWorkRect.bottom - frontWorkRect.top};
        Blit(kPrimarySurface, frontWorkRect, kScratchSurface, srcRect, false);
    }
    inUpdate = 0;
    busy--;
}

void MouseManager::HidePointer() {
    if (++hideCount == 1 && !display.Iconic()) Update(true);
}

void MouseManager::ShowPointer(bool force) {
    if (force) hideCount = 1;
    if (hideCount > 0 && --hideCount == 0) {
        busy++;
        GetPointerPosition();
        if (!display.Iconic()) Update(true);
        busy--;
    }
}

void MouseManager::CheckUpdate() {
    // host: Time — GameTime::get GOG 0x4f82e0 (display.Time(): the app's clock)
    // not ported: TCSLock::TCSLock GOG 0x50d890 - m_sectionMouse only orders the pointer's thread against the main one;
    // this port runs on one thread (App::BeginThread starts none, h3/ui/mouse_thread.h).
    if (!(timersGuard & 1)) {
        timersGuard |= 1;
        updateTime = display.Time() + 33;
    }
    if (!(timersGuard & 2)) {
        timersGuard |= 2;
        animateTime = display.Time() + 100;
    }
    if (display.Iconic()) return;
    auto isPast = [&](uint32_t t) { return static_cast<long>(display.Time() - t) >= 0; };
    auto nextFrameTime = [&](uint32_t t, long interval) {
        long lag = static_cast<long>(display.Time() - t);
        if (interval > lag) lag = interval;
        return t + uint32_t(lag);
    };
    if (isPast(updateTime) && busy == 0) {
        updateTime = nextFrameTime(updateTime, 33);
        Update(false);
        if (display.OwnThread()) {
            if (currentX < 0 || currentX >= Layout().w || currentY < 0 || currentY >= Layout().h) {
                if (!systemPointerIsOn) {
                    ShowSystemCursor(true);
                    systemPointerIsOn = 1;
                }
            } else if (systemPointerIsOn) {
                ShowSystemCursor(false);
                systemPointerIsOn = 0;
            }
        }
    }
    if (isPast(animateTime) && busy == 0) {
        animateTime = nextFrameTime(animateTime, 100);
        if (set == kSpellSet) {
            const int n = sprite ? SpriteFrames(*sprite, 0) : 0;
            if (n <= 0) {  // the original divides by zero
                ++undefined;
                return;
            }
            LoadFrame((frame + 1) % n);
            Update(true);
        }
    }
}

void MouseManager::LoadFrame(int newFrame) {
    const uint32_t g = display.greenMask, b = display.blueMask;
    display.Fill(kPointerSurface, ((g * 255) / 255 & g) | ((b * 255) / 255 & b));
    // The local bitmap over the locked surface is the display's (Lock):
    // Inlined here: Bitmap16Bit::Bitmap16Bit GOG 0x44df70, Bitmap16Bit::reference GOG 0x44e250
    // Inlined here: Bitmap16Bit::~Bitmap16Bit GOG 0x44e100 (Unlock)
    if (Bitmap16* bitmap = display.Lock(kPointerSurface)) {
        if (!sprite || newFrame < 0 || newFrame >= SpriteFrames(*sprite, 0))
            ++undefined;
        else
            SpriteDrawPointer(*sprite, ui.blend, newFrame, *bitmap, 0, 0, false);
        display.Unlock(kPointerSurface);
        frame = newFrame;
    }
}

void MouseManager::ShowSystemCursor(bool showIt) {
    if (showIt) {
        display.ShowCursor(true);
        HidePointer();
    } else {
        ShowPointer(false);
        display.ShowCursor(false);
    }
}

}  // namespace h3::ui::advmap

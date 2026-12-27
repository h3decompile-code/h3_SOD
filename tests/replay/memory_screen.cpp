// See memory_screen.h.
#include "replay/memory_screen.h"

#include <algorithm>
#include <cstring>
#include <vector>

namespace replay {
namespace {

constexpr int kDesktopWidth = 1920, kDesktopHeight = 1200, kBits = 16;

void Format565(DDPIXELFORMAT& f) {
    f = {};
    f.dwSize = sizeof f;
    f.dwFlags = DDPF_RGB;
    f.dwRGBBitCount = kBits;
    f.dwRBitMask = 0xf800;
    f.dwGBitMask = 0x07e0;
    f.dwBBitMask = 0x001f;
}

struct Clipper : IDirectDrawClipper {
    ULONG refs = 1;
    HWND window = nullptr;
    HRESULT WINAPI QueryInterface(REFIID, void** o) override { *o = nullptr; return E_NOINTERFACE; }
    ULONG WINAPI AddRef() override { return ++refs; }
    ULONG WINAPI Release() override {
        const ULONG n = --refs;
        if (!n) delete this;
        return n;
    }
    HRESULT WINAPI GetClipList(LPRECT, LPRGNDATA, LPDWORD) override { return DDERR_NOCLIPLIST; }
    HRESULT WINAPI GetHWnd(HWND* w) override { *w = window; return DD_OK; }
    HRESULT WINAPI Initialize(LPDIRECTDRAW, DWORD) override { return DD_OK; }
    HRESULT WINAPI IsClipListChanged(BOOL* c) override { *c = FALSE; return DD_OK; }
    HRESULT WINAPI SetClipList(LPRGNDATA, DWORD) override { return DD_OK; }
    HRESULT WINAPI SetHWnd(DWORD, HWND w) override { window = w; return DD_OK; }
    virtual ~Clipper() = default;
};

struct Surface : IDirectDrawSurface {
    ULONG refs = 1;
    int w, h;
    std::vector<uint16_t> pixels;
    DDCOLORKEY key{};
    DWORD caps;
    Surface(int width, int height, DWORD c) : w(width), h(height), pixels(size_t(width) * size_t(height)), caps(c) {}
    virtual ~Surface() = default;
    int Pitch() const { return w * 2; }

    HRESULT WINAPI QueryInterface(REFIID, void** o) override { *o = nullptr; return E_NOINTERFACE; }
    ULONG WINAPI AddRef() override { return ++refs; }
    ULONG WINAPI Release() override {
        const ULONG n = --refs;
        if (!n) delete this;
        return n;
    }
    HRESULT WINAPI AddAttachedSurface(LPDIRECTDRAWSURFACE) override { return DD_OK; }
    HRESULT WINAPI AddOverlayDirtyRect(LPRECT) override { return DD_OK; }
    HRESULT WINAPI Blt(LPRECT to, LPDIRECTDRAWSURFACE from, LPRECT source, DWORD flags, LPDDBLTFX fx) override {
        const RECT t = to ? *to : RECT{0, 0, w, h};
        if (!from) {
            const uint16_t c = fx && (flags & DDBLT_COLORFILL) ? uint16_t(fx->dwFillColor) : 0;
            for (LONG y = std::max<LONG>(t.top, 0); y < t.bottom && y < h; ++y)
                for (LONG x = std::max<LONG>(t.left, 0); x < t.right && x < w; ++x) pixels[size_t(y * w + x)] = c;
            return DD_OK;
        }
        const Surface& s = *static_cast<Surface*>(from);
        const RECT q = source ? *source : RECT{0, 0, s.w, s.h};
        const LONG tw = t.right - t.left, th = t.bottom - t.top, sw = q.right - q.left, sh = q.bottom - q.top;
        if (tw <= 0 || th <= 0 || sw <= 0 || sh <= 0) return DDERR_INVALIDRECT;
        const bool keyed = (flags & DDBLT_KEYSRC) != 0;
        for (LONG y = 0; y < th; ++y)
            for (LONG x = 0; x < tw; ++x) {
                const LONG ty = t.top + y, tx = t.left + x, sy = q.top + y * sh / th, sx = q.left + x * sw / tw;
                if (tx < 0 || ty < 0 || tx >= w || ty >= h || sx < 0 || sy < 0 || sx >= s.w || sy >= s.h) continue;
                const uint16_t p = s.pixels[size_t(sy * s.w + sx)];
                if (!keyed || p != uint16_t(s.key.dwColorSpaceLowValue)) pixels[size_t(ty * w + tx)] = p;
            }
        return DD_OK;
    }
    HRESULT WINAPI BltBatch(LPDDBLTBATCH, DWORD, DWORD) override { return DDERR_UNSUPPORTED; }
    HRESULT WINAPI BltFast(DWORD x, DWORD y, LPDIRECTDRAWSURFACE from, LPRECT source, DWORD flags) override {
        const Surface& s = *static_cast<Surface*>(from);
        const RECT q = source ? *source : RECT{0, 0, s.w, s.h};
        RECT t{LONG(x), LONG(y), LONG(x) + q.right - q.left, LONG(y) + q.bottom - q.top};
        return Blt(&t, from, source, (flags & DDBLTFAST_SRCCOLORKEY) ? DDBLT_KEYSRC : 0, nullptr);
    }
    HRESULT WINAPI DeleteAttachedSurface(DWORD, LPDIRECTDRAWSURFACE) override { return DD_OK; }
    HRESULT WINAPI EnumAttachedSurfaces(LPVOID, LPDDENUMSURFACESCALLBACK) override { return DD_OK; }
    HRESULT WINAPI EnumOverlayZOrders(DWORD, LPVOID, LPDDENUMSURFACESCALLBACK) override { return DD_OK; }
    HRESULT WINAPI Flip(LPDIRECTDRAWSURFACE, DWORD) override { return DD_OK; }
    HRESULT WINAPI GetAttachedSurface(LPDDSCAPS, LPDIRECTDRAWSURFACE*) override { return DDERR_NOTFOUND; }
    HRESULT WINAPI GetBltStatus(DWORD) override { return DD_OK; }
    HRESULT WINAPI GetCaps(LPDDSCAPS c) override { c->dwCaps = caps; return DD_OK; }
    HRESULT WINAPI GetClipper(LPDIRECTDRAWCLIPPER*) override { return DDERR_NOCLIPPERATTACHED; }
    HRESULT WINAPI GetColorKey(DWORD, LPDDCOLORKEY k) override { *k = key; return DD_OK; }
    HRESULT WINAPI GetDC(HDC*) override { return DDERR_CANTCREATEDC; }
    HRESULT WINAPI GetFlipStatus(DWORD) override { return DD_OK; }
    HRESULT WINAPI GetOverlayPosition(LPLONG, LPLONG) override { return DDERR_NOTAOVERLAYSURFACE; }
    HRESULT WINAPI GetPalette(LPDIRECTDRAWPALETTE*) override { return DDERR_NOPALETTEATTACHED; }
    HRESULT WINAPI GetPixelFormat(LPDDPIXELFORMAT f) override { Format565(*f); return DD_OK; }
    HRESULT WINAPI GetSurfaceDesc(LPDDSURFACEDESC d) override {
        const DWORD size = d->dwSize;
        std::memset(d, 0, sizeof *d);
        d->dwSize = size ? size : DWORD(sizeof *d);
        d->dwFlags = DDSD_WIDTH | DDSD_HEIGHT | DDSD_PITCH | DDSD_PIXELFORMAT | DDSD_CAPS | DDSD_LPSURFACE;
        d->dwWidth = DWORD(w);
        d->dwHeight = DWORD(h);
        d->lPitch = Pitch();
        d->lpSurface = pixels.data();
        d->ddsCaps.dwCaps = caps;
        Format565(d->ddpfPixelFormat);
        return DD_OK;
    }
    HRESULT WINAPI Initialize(LPDIRECTDRAW, LPDDSURFACEDESC) override { return DD_OK; }
    HRESULT WINAPI IsLost() override { return DD_OK; }
    HRESULT WINAPI Lock(LPRECT r, LPDDSURFACEDESC d, DWORD, HANDLE) override {
        GetSurfaceDesc(d);
        if (r) d->lpSurface = pixels.data() + r->top * w + r->left;
        return DD_OK;
    }
    HRESULT WINAPI ReleaseDC(HDC) override { return DD_OK; }
    HRESULT WINAPI Restore() override { return DD_OK; }
    HRESULT WINAPI SetClipper(LPDIRECTDRAWCLIPPER) override { return DD_OK; }
    HRESULT WINAPI SetColorKey(DWORD, LPDDCOLORKEY k) override {
        if (k) key = *k;
        return DD_OK;
    }
    HRESULT WINAPI SetOverlayPosition(LONG, LONG) override { return DD_OK; }
    HRESULT WINAPI SetPalette(LPDIRECTDRAWPALETTE) override { return DD_OK; }
    HRESULT WINAPI Unlock(LPVOID) override { return DD_OK; }
    HRESULT WINAPI UpdateOverlay(LPRECT, LPDIRECTDRAWSURFACE, LPRECT, DWORD, LPDDOVERLAYFX) override { return DD_OK; }
    HRESULT WINAPI UpdateOverlayDisplay(DWORD) override { return DD_OK; }
    HRESULT WINAPI UpdateOverlayZOrder(DWORD, LPDIRECTDRAWSURFACE) override { return DD_OK; }
};

struct DirectDraw : IDirectDraw {
    ULONG refs = 1;
    virtual ~DirectDraw() = default;
    HRESULT WINAPI QueryInterface(REFIID, void** o) override { *o = nullptr; return E_NOINTERFACE; }
    ULONG WINAPI AddRef() override { return ++refs; }
    ULONG WINAPI Release() override {
        const ULONG n = --refs;
        if (!n) delete this;
        return n;
    }
    HRESULT WINAPI Compact() override { return DD_OK; }
    HRESULT WINAPI CreateClipper(DWORD, LPDIRECTDRAWCLIPPER* c, IUnknown*) override { *c = new Clipper; return DD_OK; }
    HRESULT WINAPI CreatePalette(DWORD, LPPALETTEENTRY, LPDIRECTDRAWPALETTE*, IUnknown*) override { return DDERR_UNSUPPORTED; }
    HRESULT WINAPI CreateSurface(LPDDSURFACEDESC d, LPDIRECTDRAWSURFACE* s, IUnknown*) override {
        const DWORD caps = d->dwFlags & DDSD_CAPS ? d->ddsCaps.dwCaps : 0;
        const bool primary = (caps & DDSCAPS_PRIMARYSURFACE) != 0;
        *s = new Surface(primary ? kDesktopWidth : int(d->dwWidth), primary ? kDesktopHeight : int(d->dwHeight), caps);
        return DD_OK;
    }
    HRESULT WINAPI DuplicateSurface(LPDIRECTDRAWSURFACE, LPDIRECTDRAWSURFACE*) override { return DDERR_CANTDUPLICATE; }
    HRESULT WINAPI EnumDisplayModes(DWORD, LPDDSURFACEDESC, LPVOID, LPDDENUMMODESCALLBACK) override { return DD_OK; }
    HRESULT WINAPI EnumSurfaces(DWORD, LPDDSURFACEDESC, LPVOID, LPDDENUMSURFACESCALLBACK) override { return DD_OK; }
    HRESULT WINAPI FlipToGDISurface() override { return DD_OK; }
    HRESULT WINAPI GetCaps(LPDDCAPS, LPDDCAPS) override { return DD_OK; }
    HRESULT WINAPI GetDisplayMode(LPDDSURFACEDESC d) override {
        d->dwFlags = DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
        d->dwWidth = kDesktopWidth;
        d->dwHeight = kDesktopHeight;
        Format565(d->ddpfPixelFormat);
        return DD_OK;
    }
    HRESULT WINAPI GetFourCCCodes(LPDWORD n, LPDWORD) override { *n = 0; return DD_OK; }
    HRESULT WINAPI GetGDISurface(LPDIRECTDRAWSURFACE*) override { return DDERR_NOTFOUND; }
    HRESULT WINAPI GetMonitorFrequency(LPDWORD f) override { *f = 60; return DD_OK; }
    HRESULT WINAPI GetScanLine(LPDWORD l) override { *l = 0; return DD_OK; }
    HRESULT WINAPI GetVerticalBlankStatus(LPBOOL b) override { *b = TRUE; return DD_OK; }
    HRESULT WINAPI Initialize(GUID*) override { return DD_OK; }
    HRESULT WINAPI RestoreDisplayMode() override { return DD_OK; }
    HRESULT WINAPI SetCooperativeLevel(HWND, DWORD) override { return DD_OK; }
    HRESULT WINAPI SetDisplayMode(DWORD, DWORD, DWORD) override { return DD_OK; }
    HRESULT WINAPI WaitForVerticalBlank(DWORD, HANDLE) override { return DD_OK; }
};

}  // namespace

HRESULT WINAPI MemoryDirectDrawCreate(GUID*, IDirectDraw** out, IUnknown*) {
    *out = new DirectDraw;
    return DD_OK;
}

int WINAPI MemoryDeviceCaps(HDC dc, int index) {
    if (index == BITSPIXEL) return kBits;
    if (index == HORZRES) return kDesktopWidth;
    if (index == VERTRES) return kDesktopHeight;
    return GetDeviceCaps(dc, index);
}

}  // namespace replay

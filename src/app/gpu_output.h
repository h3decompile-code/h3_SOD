#pragma once
// The GPU output of h3_game (our own code, not a port): the software surface drawn by the ported code is uploaded as
// a texture (converted to BGRA8 on upload, any size and format of gpu_layout.h) and drawn by a shader into the
// window's swap chain, letterboxed, with a nearest / linear / sharp filter, vsync on or off. Direct3D 11 through the
// system's d3d11.dll and d3dcompiler_47.dll, both loaded at run time: without them (or without a device) Create fails
// and the platform keeps the GDI output.
//
// Pacing: the game presents after every blit (robAppBlit) and on every pointer move. With vsync on, a frame is handed
// to the swap chain only when its frame-latency object says the queue has room; otherwise it is kept and presented by
// Flush (the message pump) or the next Present, so the game never waits on the vertical blank.
#include <memory>
#include <string>
#include <vector>

#include "app/gpu_layout.h"

namespace app {

// The [Output] section of an ini file (h3_game.ini: Mode, Display, LastFullscreen, Resolution, ColorDepth, Filter,
// Aspect, VSync, Fps, and the older Fullscreen); missing keys empty.
OutputArgs ReadOutputIni(const std::string& path);

class GpuOutput {
public:
    GpuOutput();
    ~GpuOutput();
    GpuOutput(const GpuOutput&) = delete;
    GpuOutput& operator=(const GpuOutput&) = delete;

    // The device and the swap chain for the window; false with `error` set when it cannot be made.
    bool Create(void* hwnd, const OutputSettings& settings, std::string& error);
    std::string Info() const;  // what was created (adapter kind, swap effect, tearing, waitable)

    // A new frame: `height` rows of `width` pixels, `pitch` bytes apart.
    void Present(const void* pixels, int width, int height, int pitch, SurfaceFormat format);
    // A kept frame presented once the swap chain takes it (called from the message pump).
    void Flush();
    bool Waits() const;  // a picture is with the card and not yet shown
    bool HasRoom();      // the swap chain takes a picture now
    // The last frame drawn again (WM_PAINT, a resize).
    void Redraw();
    // The client area changed size.
    void Resize(int clientW, int clientH);
    // The last frame as it stands in the swap chain's buffer, drawn into it once more but not presented: rows of 0xRRGGBB.
    bool ReadBack(std::vector<uint32_t>& pixels, Size& size);
    void SetFilter(OutputFilter f);
    void SetVsync(bool on);

    // Why HD's filter could not be drawn (the sharp one is, in its place) or the buffer did not take the window's size; empty: it could, or it was told already.
    std::string TakeFilterError();

    // The rectangle of the client area the surface is drawn into, and the surface's size (0 before the first frame).
    Viewport View() const;
    int SurfaceWidth() const;
    int SurfaceHeight() const;

private:
    struct Impl;
    std::unique_ptr<Impl> d_;
};

}  // namespace app

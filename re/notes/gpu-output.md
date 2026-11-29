# The GPU output of h3_game (2026-11-18, round `gpu-output`)

The renderer decision of 2026-11-18 (docs/handoff.md, roadmap item 6): hybrid. The drawing stays the ported software
code (pixel-exact, diff-tested, today a 16-bit RGB565 800x600 buffer); the output is ours. Two outputs exist and both
stay; a run-time option picks one. **The default is still `gdi`** until decided otherwise.

## How to switch

Command line (overrides the ini key by key):

```
h3_game --output gdi|d3d11 [--filter nearest|linear|sharp] [--fullscreen 0|1] [--vsync 0|1] [--aspect 0|1]
```

`h3_game.ini` in the writable folder (the game folder, or `--user DIR`; for the reference copy `<exe folder>\h3_user`):

```
[Output]
Mode=d3d11        ; gdi (default) | d3d11 (also: gpu, new / old)
Filter=sharp      ; nearest | linear (bilinear, smooth) | sharp (default)
Fullscreen=0      ; borderless on the window's monitor
VSync=1
Aspect=1          ; 0: stretch to the window
```

Boolean values take 1/0, on/off, yes/no, true/false. A bad value is skipped with a line in the log
(`h3_game.ini: bad ...` / `command line: bad ...`). The first log line names the output in use, e.g.
`output: d3d11, filter sharp, windowed, vsync on, aspect kept (hardware, flip model, latency object, tearing allowed, dpi 144)`.
In the D3D11 output **Alt+Enter** toggles windowed / borderless fullscreen (the key does not reach the game).
The headless mode (the end-to-end test) creates no window and reads no ini.

## The pieces

- `src/app/gpu_layout.*` (pure, unit-tested in `tests/unit/test_gpu_layout.cpp`): the settings (`OutputSettings`,
  `ResolveOutputSettings`: defaults < ini < command line), `FitViewport` (aspect-kept letterbox or stretch),
  `MapToSurface` (a client point to the surface pixel: floor of the scaled offset, clamped, so a point on a bar lands on
  the nearest edge pixel), `ConvertRow` (565 / 555 / XRGB8888 to BGRA8, 5/6-bit channels widened by bit replication).
  Nothing assumes 800x600 or 16 bits: the texture is (re)made at the size of the frame it gets, and the formats include
  the 32-bit one the HD surface will need.
- `src/app/gpu_output.*`: Direct3D 11 through the system's `d3d11.dll` and `d3dcompiler_47.dll`, both loaded at run
  time (h3app is also linked into h3_difftest: its imports are unchanged). Device: hardware, else WARP. Swap chain:
  flip-discard with the frame-latency waitable object (and ALLOW_TEARING when DXGI 1.5 has it), else flip-sequential,
  else the legacy blt model. The frame is converted on upload into a dynamic BGRA8 texture; one full-viewport triangle,
  the pixel shader samples it with a point or a linear sampler; `sharp` remaps the texel coordinate (nearest inside a
  texel, a blend one output pixel wide at its border: crisp and even at non-integer scales). The shader is compiled at
  start (vs_4_0 / ps_4_0, feature level 10.0+).
- Pacing: the game presents after every blit and every pointer move. With vsync on, a frame goes to the swap chain only
  when the latency object (max latency 1) is signalled; otherwise it is kept and `Flush` (called by `Platform::Pump`)
  or the next Present hands it over. The game never blocks on the vertical blank; the newest frame wins. Vsync off:
  Present(0) (with tearing when allowed).
- `src/app/platform.*`: `Platform::output` (set by `App::Run` from the ini and `Options::output`); in `d3d11` mode the
  window is `WS_OVERLAPPEDWINDOW` (resizable, maximisable, min a quarter of the surface) and **per-monitor DPI aware**
  (V2, set on the thread before the window is made): on a 150 % display Windows otherwise stretches the DPI-unaware
  window's picture once more, blurred, past the output's filter. The initial client size is 800x600 x scale x DPI/96;
  WM_DPICHANGED takes the suggested rectangle. Mouse messages go through `ClientToSurface` (the letterbox mapping in
  d3d11, `/ scale` in gdi). WM_SIZE resizes the swap chain buffers; WM_PAINT redraws the last frame. If any step of
  the device fails, the window is destroyed, the DPI context restored and the GDI window made as without the option
  (`output: d3d11 unavailable (...), using gdi`).
- The GDI output is unchanged (StretchDIBits of the RGB565 frame, the fixed 800x600 x scale window, DPI-unaware).
- `SaveBmp` (the script's `shot`) still writes the software frame, not the window.

## Checked by hand (2026-11-18, a 2560x1600 monitor at 150 %)

Driven from outside by posting real window messages at client coordinates (so the mouse mapping is what is tested),
screen captures of the window:
- d3d11 default: main menu at 1200x900 physical client (crisp, no DWM blur); window resized to 1600x900 (bars left and
  right): a click at the mapped point of "New Game" opened its submenu, the pointer drawn where expected; Single ->
  the lobby -> Begin on map_ru.h3m; resized to 1000x1000 (bars above and below): the intro message's OK button hit.
- Alt+Enter: borderless 2560x1600 (bars left and right), the "robbed" message's OK hit, the hero moved onto the
  pikemen by two map clicks, the battle opened (the status line follows the pointer over the field); Alt+Enter back to
  the 1000x1000 window, the combat options button opened the battle options window.
- ini `Mode=d3d11 Filter=nearest VSync=0 Fullscreen=1` with `--fullscreen 0`: windowed nearest, vsync off, menu click
  at 1000x750 right. `--output gdi` over that ini: the old output, click right. `--output vulkan`: a warning, the ini's
  values used.
- Not checked by hand: the fallback to GDI on a machine without a D3D11 device (the code path only), a second monitor
  of another DPI, the WARP device.

## Left / ideas

- An options-window control for the output (the in-game settings page of the mod version: Graphics tab).
- Exclusive fullscreen / a display-mode change: not planned (borderless covers it).
- The HD surface (32-bit, any size): `Platform` still owns an 800x600 RGB565 buffer (`kWidth`, `kHeight`); the GPU path
  takes width, height, pitch and format per frame, so only the platform's buffer and the GDI path need to grow.
- Integer-only scaling (pixel-perfect with larger bars) could be one more filter value.

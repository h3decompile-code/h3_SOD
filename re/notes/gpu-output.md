# The GPU output of h3_game (2026-11-18, round `gpu-output`)

The renderer decision of 2026-11-18 (docs/handoff.md, roadmap item 6): hybrid. The drawing stays the ported software
code (pixel-exact, diff-tested, a 16 or 32-bit buffer of any size); the output is ours. Two outputs exist and both
stay; a run-time option picks one. **The default is still `gdi`** until decided otherwise.

## The settings

The player changes them in the window "Graphics..." (main menu and system options; section "The graphics window").
They live in `[Output]` of `h3_game.ini` (H3SOD_Data of the writable folder):

```
[Output]
Mode=gdi               ; gdi (default) | d3d11 (also: gpu, new / old)
Display=window         ; window (default) | full
WindowSize=800x600     ; the window's inside in the monitor's own pixels
WindowScale=1          ; 1 .. 10: how many times the picture is larger than what the game draws, in the window
FullScale=1            ; the same on the full screen, whose size is the monitor's
ColorDepth=16          ; 16 | 32
Filter=sharp           ; nearest | linear (bilinear, smooth) | sharp (default) | one of HD Mod's, see "HD Mod's filters"
VSync=1                ; d3d11 only
SystemCursor=1         ; the pointer as Windows' cursor (HD Mod's Graphics.SystemCursors); 0: drawn into the picture
Fps=0                  ; 1: the frame counter in the top left corner
DarkTransitions=1      ; the original's fades, on its own screen size only (HD Mod's UI.DarkTransitions)
```

The command line goes over the file key by key and is never written to it:

```
h3_game --output gdi|d3d11 --display window|full --window-size WxH --scale X --color-depth 16|32
        --filter nearest|linear|sharp|<HD's name> --vsync 0|1 [--fullscreen 0|1] [--fps 0|1]
        --system-cursor 0|1 --dark-transitions 0|1 --resolution WxH
```

`--scale` is that of the display mode in use. `--resolution` is the size the game draws (the tests' switch): the window
or the scale is worked out from it, as from an old file's `Resolution` (below).

**Files of before 2026-12-25** had `Resolution` (the size the game draws), `Display=window|native|scaled`,
`LastFullscreen` and `Aspect`. A file without `WindowSize` is read their way and shows the same picture (`TakeGameSize`):
- window: the resolution times the desktop's scale where that fitted, at that scale; else the resolution at 1;
- scaled: the full screen at monitor / resolution. A resolution of another shape than the monitor's had bars (or was
  stretched, `Aspect=0`); now the same height or width fills the screen and more of the map is seen;
- native: the full screen at 1.
The next change writes the new keys and takes the old ones out.

`Fullscreen=1` / `--fullscreen 1` is the older switch; `Display` goes over it. Boolean values take 1/0,
on/off, yes/no, true/false. A bad value is skipped with a line in the log. The log's `output:` line names what is in use.
Until 2026-12-22 the resolution and the colours were rows of the Mods window (`[Mod.hd]` of h3_mod.ini): where the new
store has no value of its own and HD Mod's group was on, they are carried over at the first start (`CarryOldRows`).
The headless mode (the end-to-end test) creates no window and reads no ini.

## The display modes

Both are windows; the monitor's own mode is never changed.

| Mode | Window | Picture's size on the screen | Surface |
|---|---|---|---|
| `window` | with a frame, resizable | `WindowSize` (shrunk where it does not fit the desktop) | `WindowSize / WindowScale` |
| `full` | borderless over the monitor it is on | the monitor's | `monitor / FullScale` |

- The surface is the size divided by the scale, each side rounded (`GameSize`): 2560x1600 at 1.5 is 1707x1067, HD Mod's
  own on a desktop at 150%. The scales offered go from 1 (1.3 on a monitor of 5120: the game takes 4000 at most) in steps
  of 0.05 as far as 800x600 is left; a carried-over scale between two steps stays until the knob is moved.
- Proportions are always kept. The bars of up to a pixel and a half of the surface that the rounding would leave are
  filled (`FitViewport`); real bars are seen only while the size changes, or in a window of a shape under 800x600.
- The recommended scale (`RecommendedScale`): the desktop's; at 100% 1, and 2 on a monitor over 1600 lines.
- One kind of window serves both outputs and is always per-monitor DPI aware (V2).
- A stored window larger than the monitor: the largest usual size that fits, for this run; the stored value stays.
- The window sized by its edges, maximised or put to half the screen has that size from then on (stored): while it is
  dragged the old picture is stretched, then the game draws the new size at the same scale.
- Alt+Enter (both outputs) switches window / full screen and is stored. At first the old surface is shown in the new
  window, as HD's is; where no window of the game is open it is made anew for the new size (`App::PictureIdle`).
- The mouse: `MapToSurface` gives the picture's first and last drawn pixel the surface's first and last, so the map
  scrolls at the edges at every scale.
- A D3D11 flip-model window cannot show GDI drawing any more: `d3d11` -> `gdi` makes a new window in its place.

## The graphics window

`src/h3/ui/mods/graphics_window.*` (the window, the list of a field's values, the question), `src/app/graphics_model.*`
(the rows; pure, unit-tested), `src/app/graphics.cpp` (App: store, apply, rebuild).

- The rows: renderer, display mode, resolution (the picture's size on the screen; the monitor's and grey on the full
  screen), scale (a slider; its hint names the size the game draws), smoothing (the filters, each with a hint of its own
  while the pointer is on it in the list; grey at scale 1), the check boxes.
- Nothing is in force before "Apply". Renderer, smoothing, vsync, the pointer, the fades and the frame counter then
  change in the open window.
- The frame counter is drawn into the presented picture only, never into the game's buffer; a dot is two pixels of the
  surface, more where the window shows it smaller.
- A new surface size or colour depth needs a new surface, and every open window is laid out for the old one and keeps pixels of
  it. So the surface is made anew only where no window is open (`App::RebuildScreen`):
  - main menu: `MainMenu::kRebuildScreen` ends the menu, OldMain rebuilds and opens it again;
  - a game: the graphics and system options windows close, and `AdvManager::Main` calls `Game::RebuildScreen` once only
    the adventure window is left: the window closed and opened again over the same middle of the map, its buttons as
    they were. No game state changes, nothing is drawn from the generator.
- Pictures need no reload: they and their palettes hold both formats. Only HD's composed frame is made again.
- A new display mode, size or scale asks "Keep these settings?"; after 15 seconds without an answer, or on "Go back", the old
  settings return. The file is written only after "Keep". Other changes are written at once.
- Without a Direct3D 11 device the renderer row is grey with the reason; a failed start falls back to GDI and says so.

## HD Mod's filters

HD.MCR (5.0 RC76), the module of the shipped `Graphics.Mode=5`, enlarges the picture with one of twelve filters; the shipped ini has
2 for the simple and the complex processor alike. All twelve are in the list and in `Filter`:

| HD's | Name in the ini | Steps |
|---|---|---|
| 0 Off | nearest (ours of old: the same) | x * GameW / ShownW |
| 1 Bilinear Sharper | bilinear-sharper | bilinear, (10c - right - down) / 8 |
| 2 Bilinear 2xSharper, **shipped** | bilinear-2xsharper | bilinear, c + c/2 - right/4 - down/4 |
| 3 Bilinear + Sharpen | bilinear-sharpen | bilinear, unsharp mask 0.2 |
| 4, 5 Scale2x | scale2x, scale2x-sharper | twice as large by Scale2x, bilinear; 5: as 1's sharpening |
| 6 SmoothSaI x2 + Bilinear 2xSharper | smoothsai-2xsharper | SmoothSaI, (18c - r - d) / 16, bilinear, (6c - r - d) / 4 |
| 7 SmoothSaI x2 + Bilinear + Sharpen | smoothsai-sharpen | SmoothSaI, bilinear, unsharp mask 0.25 |
| 8, 9 xBRZ | xbrz, xbrz-sharper | xBRZ x2, bilinear; 9: as 1's sharpening |
| 10 xBRZ x2 + Bilinear 1.5xSharper | xbrz-1.5xsharper | xBRZ x2, bilinear, (18c - r - d) / 16, (10c - r - d) / 8 |
| 11 xBRZ x2 + Bilinear + Sharpen | xbrz-sharpen | xBRZ x2, bilinear, unsharp mask 0.15 |

- The steps are written once, `src/app/hd_scale_stages.inc`, and compiled twice: as C++ (`app/hd_scale.*`, for the comparison) and as
  the output's pixel shaders (`app/gpu_scale.*`, one pass a step).
- Compared: `HdScale_Filters` on the HD stand calls the module's own twelve functions on 366 pictures (noise, figures, near colours;
  five sizes): **no pixel differs**. `HdScale_Shaders` (h3_unit) draws the shaders on Windows' software device and compares them with the
  C++: one pixel in a thousand may differ. Only one thread of HD's is compared (its shipped `Graphics.Threads=0`).
- HD's marks at the edges are kept: the last column and row are blended with the black border of its buffers, the unsharp mask leaves
  the first row and column black.
- A picture as large as its place on the screen is copied, as HD does.
- Ctrl with + or - of the numeric pad takes the next or the previous filter, stores it and shows its name for 1.5 seconds. HD shows a
  message box that closes after as long; ours is a line over the picture. The list holds our own "linear" and "sharp" too.
- A first start and "Defaults" take HD's shipped filter; a stored one stays. Hidden and scripted runs without settings keep "sharp".
- The GDI output has none of them: it draws as with "sharp", and the row's hint says so.
- The algorithms of xBRZ and SmoothSaI are known from programs under the GPL. The text here is our own, written from what the
  module does; none of that source was used.

## The pointer

- `SystemCursor=1` (what a player without settings gets, as HD Mod ships it): `src/app/system_cursor.*` makes a 32-bit
  cursor with an alpha mask of the pointer's DEF frame, `Platform` gives it to Windows. No picture is presented for a move
  of the mouse any more. The cursor grows with the picture's scale, 128 pixels at most, by the output's filter.
- As HD's it stays while the game hides its own pointer (a hero's walk, a video) and is gone under a quick view only.
- Runs without settings (hidden, scripted) keep the drawn pointer: `OutputSettings::systemCursor` is false. Screenshots
  and the control API show the pointer in both modes (`Platform::Frame`).

## The cost of the outputs

StretchDIBits to 2560x1600 (memory bitmap, 2026-12-22, ms a frame): nearest 4-7 at 32 bits, 19-58 at 16 bits (GDI
converts the format while scaling); blended (smooth, or sharp at a broken scale) 22-35; one to one 5-7. So GDI is fine
in a window and in the native mode and slow in the scaled full screen; Direct3D 11 costs under 1 ms there.

Since 2026-12-28 whole pixels are scaled by our own `ScaleNearest`, then drawn one to one: 1-4 ms at 16 and 32 bits. GDI's stretch doubles other columns and
rows in a window than in a bitmap of memory (at 1.5: from 0 0 1 2 2 3 against 0 1 1 2 3 3), whatever the clip region is; HALFTONE is the same in both.
Ours takes the pixel a click there means (`MapToSurface`). Checked by `h3_replay_viewer_smoke jumps` (the script's `unseen`).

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
- `src/app/platform.*`: `Platform::output` is what is in force; `ApplyOutput` changes all of it but the surface,
  `RebuildSurfaces` makes the surface. WM_DPICHANGED takes the suggested rectangle, WM_DISPLAYCHANGE covers the monitor
  again. WM_SIZE resizes the swap chain buffers; WM_PAINT redraws the last frame.
- `SaveBmp` (the script's `shot`) still writes the software frame, not the window.

## Checked

`tests/unit/test_gpu_layout.cpp` (parse, store, carry-over, override, sizes, viewport and mouse in every mode, the rows)
and `h3_graphics_smoke` (three ctest parts: start, menu, map), which drives the hidden game: after each live change the
menu equals, pixel for pixel, the menu of a restarted game; the map shows nothing that a game started with those settings
does not; the count-down; Alt+Enter and a click through real window messages in the scaled full screen.
`h3_graphics_smoke <h3_game> look` with `H3_GRAPHICS_KEEP` takes pictures in both languages.

## Checked by hand (2026-11-18, before the display modes; a 2560x1600 monitor at 150 %)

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

- Not tested: two monitors of different DPI (only one here); a machine without Direct3D 11.
- Integer-only scaling (pixel-perfect with larger bars) could be one more filter value.

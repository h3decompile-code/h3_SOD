# The UI base: 16-bit drawing, windows, widgets, dialogs

Port: `src/h3/ui/` (namespace `h3::ui`). Reference: the GOG exe; homm3-decomp's `bitmap16.cpp`, `bitmap816.cpp`,
`csprite.cpp`, `widget.cpp`, `window.cpp`, `winmgr.cpp`, `inputmgr.cpp`, `border.cpp`, `textwdgt.cpp`,
`iconwdgt.cpp`, `button.cpp`, `slider.cpp`, `textntry.cpp`, `textscroller.cpp`, `subwindow.cpp`, `dialogbox.cpp`
and `kb.cpp` (the message box) are all 100% matched there except centerWindow (a register swap) and
calculateNormalDialogSize (99.98%); the asm was read where the floating point or a stack layout mattered.

| File | What |
|---|---|
| `bitmap16.*` | Bitmap16Bit: Draw (key colour 1 when the bool is set), Grab, FillRect, FrameRect, Darken (plain, masked), Colorize (colour, HSV), Remap |
| `sprite.*` | CSprite's Draw / DrawInterface / DrawCreature / DrawAdvObj / DrawHero / DrawTile / DrawPointer over `h3/res/def.h` |
| `input.*` | inputManager: the 64-message ring, getEvent / peekEvent, asciiConvert, the scan table, the window procedure's keyboard and mouse handlers |
| `window.*` | Ui (the globals), UiHost (everything outside), widget base, heroWindow, CHeroWindowEx, TSubWindow, heroWindowManager |
| `widgets.*` | border, coloredBorderFrame, bitmapBorder (PCX), bitmapBorder16, textWidget, bitmapBackedTextWidget, iconWidget, button, textButton, type_func_button, slider, textEntryWidget, type_text_scroller + type_text_slider |
| `dialog.*` | TDialogBox (diboxbck.pcx tiles + dialgbox.def edges), CTextDialog |
| `normal_dialog.*` | normalDialog as data: TNormalDialogInfo, type_dialog_icon::set, calculateNormalDialogSize, getQuickviewSize, doNormalDialog's widget list, type_normal_dialog_frame, the box builder |

## Design

- The original's globals are fields of `Ui`: the window manager (its screen bitmap is `wm->screen`, which references
  the caller's buffer), the input manager, `g_timers`, the hover latch `widget::s_lastHoverWidget`, the left/right
  saves of button and slider, `g_inDialog`, the dialog nesting, the system and player palettes, the game's rand.
- `UiHost` is the outside world: `Time` (GameTime::get, timeGetTime), `Blit` (robAppBlit: the rectangle
  updateScreen sends to DirectDraw), the sound poll, the Windows pump, the mouse manager (main, setPointer,
  show/hide), video, dialog menus, the click sound, the help popups (right click on a CHeroWindowEx widget, on a
  message box icon).
- Resources come through the ported loaders (`h3/res/loader.h`); `Ui::Dispose` is ResourceManager::Dispose. Fonts
  loaded by widgets get the reference's signed margin index (`Ui::signedFontIndex`).
- A window owns the widgets it creates (`Own`: also in the m_widgets vector, used for hit tests and sleeping;
  `Keep`: only owned). Widgets keep the original's 16-bit fields (positions, id, status).
- Running a dialog: `WindowManager::DoDialog / DoDialogDraw / DoQuickView` with a `DialogHandler`; the message box
  builder only makes the window (the caller runs it). The exception paths of the dialog loops are not modelled.

## Behaviour worth knowing (all ported as the original has it)

- heroWindow::removeWidget unlinks twice: removing the head widget empties the whole chain (0x5fed60, asm checked).
- heroWindow::addWidget inserting before the head leaves the old head's back link null; closing the window then
  dereferences null. type_text_scroller hits it when it is a window's first widget: its open adds the lines first,
  then the scroller goes in before them as the head.
- bitmapBackedTextWidget has no destructor of its own (0x5bc6d0 is the compiler's): its picture is never released.
- updateScreen clamps a negative origin to 0 without shortening the size; restoreBackground of a subwindow updates
  one pixel more than its width.
- FillRect / FrameRect / Darken / Colorize clip only the right and bottom edges; FrameRect with a negative width
  writes before its rows. Bitmap16Bit::Draw treats the bool argument as a key colour (pixel value 1 is skipped).
- Picture widgets (bitmapBorder, bitmapBorder16, a text entry's background, the slider's bar) draw their own size from
  the picture: a picture smaller than the widget is read past its end.
- calculateNormalDialogSize indexes its two-row height arrays with `slot / iconsPerLine`: icons that do not start in
  slot 0 (one icon in slot 2) write past them, into the next locals of its frame (ebp-0x2c: iconHeight[2],
  labelHeight[2], then two scratch slots, iconsPerLine, i, iconRows, numIcons, spacing). The port models the frame;
  rows past it set `layoutUndefined`. The icon loop of doNormalDialog stops at the first empty slot, so such icons
  are measured but not shown. Its last row step always adds row 1's heights.
- type_dialog_icon::set's default arm draws resour82.def frame = resource (frame 7, ABANDONED, does not exist).
- The keyboard handler reads `g_advManager->m_advWindow->m_chatEdit->m_hasFocus` for every key while the window manager
  is open (the F1/F4 menu check).
- The DEF decoders' format-1 raw byte is written by a C++ initializer and latched by three decoders on their first
  call (`PrepareImageDecoders` in the stand; diff_def.cpp does the same).
- textEntryWidget's constructor leaves `type` (+0x68) and `cursorFlashOn` uninitialized; the port starts them at 0.
- A custom font colour 0x1ff becomes 0x200 at a `{heading}` brace: the font reads past its palette.

## Not ported / not in the reference

- heroWindow::moveWindow, saveFizzleSource / fizzleForward (non-X), flash, nextFlashFrame, fadeBlit, screenShot,
  iconBackedTextWidget, coloredBorder: no body in the GOG exe (DC/Mac sources only).
- heroWindowManager::open's DirectDraw part (initVideo) and the real blits; the scroller's z-buffer draws.
- doNormalDialog's run (timeout, network abort, pointer save/restore, video pause): the builder stops at the window.

## Tests (GOG only; `tests/difftest/ui_stand.*`, `diff_ui_*.cpp`)

The UI stand points the image's g_windowManager at a stand-in manager whose screen bitmap is a memory buffer, makes a
real inputManager (the tests post events into it), gives g_mouseManager a vtable whose main returns 0, and patches
robAppBlit (records rectangles), the timeGetTime import slot (a test clock, 7 ms a read), pollSound,
process1WindowsMessage, video, setNoDialogMenus, the pointer calls and normalDialog (records the text); g_advManager is
0 while it runs. One stand per process (the original's leaked references stay in the image's resource manager, so the
port's cache lives as long); the patches and globals are restored after each test.

- `Diff_UiBitmap16`: 40000 primitive calls (565 and 555).
- `Diff_UiSprites`: 800 DEFs, every wrapper.
- `Diff_UiWidgets`: 2000 random windows with random widgets; drawing, synthetic mouse/keyboard messages with the
  press loops, widget commands, hit tests, focus, removals, the manager's add/remove/main, centerWindow; screens,
  update rectangles, results, rewritten messages, widget state, resource reference counts.
- `Diff_UiDialogLoop`: 600 doDialog / doDialogDraw / doQuickView sessions on plain and CHeroWindowEx windows.
- `Diff_UiDialogFrames`, `Diff_UiSubWindow`, `Diff_UiFades` (fadeScreen, fizzle), `Diff_UiInputHandlers`,
  `Diff_UiIconAnimation` (nextRandomFrame with the game's rand), `Diff_UiNormalDialog` (set +
  calculateNormalDialogSize, and the image's real normalDialog captured at the window manager against the builder).

The tests keep to what the original defines: widgets fully on the screen (text 20 pixels inside), pictures at least
the widget's size, no double removal, no insertion before the head, ASCII texts in fonts whose characters from 0x80 have
negative margins, valid font colours, sliders whose bar fits the slider pictures.

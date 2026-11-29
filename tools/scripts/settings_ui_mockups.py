"""Mock-ups of the mod version's settings UI (docs/settings-ui.md) as SVG files in docs/settings-ui/.

No game art is used: frames, buttons, check boxes and textures are drawn in the game's colours. Every mock-up is at an
exact screen size (800x600, the original's, or 1707x1067, an HD resolution). Cyan numbered markers are annotations,
explained in the doc; they are not part of the UI.

    python -I tools/scripts/settings_ui_mockups.py [output dir]
"""
import os
import sys
from xml.sax.saxutils import escape

# The game's palette (approximate, drawn by hand).
GOLD = "#e8c86a"
GOLD_DARK = "#8a6420"
GOLD_LIGHT = "#fff0b0"
HEAD = "#f0d878"          # headings (font colour 7)
TEXT = "#ffffff"          # ordinary text
DIM = "#8c8474"           # disabled text
RED_PLAYER = "#9c1810"    # player colour band (red)
BLUE_PLAYER = "#1c3c9c"
NOTE = "#36d0e0"          # annotation markers (not UI)
SANS = "Verdana, Tahoma, Arial, sans-serif"
SERIF = "Georgia, 'Times New Roman', serif"

# The texts of the current mock-up's language (empty: English). Illustrative translations, not the final strings.
LANG = {}


def T(text):
    return LANG.get(text, text)


class Svg:
    def __init__(self, w, h):
        self.w, self.h = w, h
        self.parts = []

    def add(self, s):
        self.parts.append(s)

    def text(self, x, y, s, size=12, color=TEXT, anchor="start", font=SANS, weight="normal", italic=False):
        style = ' font-style="italic"' if italic else ""
        self.add(f'<text x="{x}" y="{y}" font-family="{font}" font-size="{size}" fill="{color}" '
                 f'text-anchor="{anchor}" font-weight="{weight}"{style}>{escape(s)}</text>')

    def rect(self, x, y, w, h, fill, stroke="none", sw=1, rx=0, extra=""):
        self.add(f'<rect x="{x}" y="{y}" width="{w}" height="{h}" fill="{fill}" stroke="{stroke}" '
                 f'stroke-width="{sw}" rx="{rx}" {extra}/>')

    def line(self, x1, y1, x2, y2, color, sw=1):
        self.add(f'<line x1="{x1}" y1="{y1}" x2="{x2}" y2="{y2}" stroke="{color}" stroke-width="{sw}"/>')

    def save(self, path):
        defs = f"""<defs>
  <filter id="marble" x="0" y="0" width="100%" height="100%">
    <feTurbulence type="fractalNoise" baseFrequency="0.035 0.06" numOctaves="4" seed="7"/>
    <feColorMatrix type="matrix" values="0 0 0 0 0.30  0 0 0 0 0.20  0 0 0 0 0.10  0.9 0.4 0 0 0"/>
  </filter>
  <filter id="grass" x="0" y="0" width="100%" height="100%">
    <feTurbulence type="fractalNoise" baseFrequency="0.02" numOctaves="3" seed="3"/>
    <feColorMatrix type="matrix" values="0 0 0 0 0.16  0 0 0 0 0.30  0 0 0 0 0.10  0.8 0.6 0 0 0"/>
  </filter>
  <linearGradient id="gold" x1="0" y1="0" x2="0" y2="1">
    <stop offset="0" stop-color="{GOLD_LIGHT}"/><stop offset="0.5" stop-color="{GOLD}"/>
    <stop offset="1" stop-color="{GOLD_DARK}"/>
  </linearGradient>
  <linearGradient id="btn" x1="0" y1="0" x2="0" y2="1">
    <stop offset="0" stop-color="#7a5626"/><stop offset="1" stop-color="#3a240e"/>
  </linearGradient>
  <linearGradient id="btnOn" x1="0" y1="0" x2="0" y2="1">
    <stop offset="0" stop-color="#a87a30"/><stop offset="1" stop-color="#5a3a14"/>
  </linearGradient>
  <linearGradient id="sunken" x1="0" y1="0" x2="0" y2="1">
    <stop offset="0" stop-color="#140c04"/><stop offset="1" stop-color="#2a1c0c"/>
  </linearGradient>
</defs>"""
        body = "\n".join(self.parts)
        with open(path, "w", encoding="utf-8") as f:
            f.write(f'<svg xmlns="http://www.w3.org/2000/svg" width="{self.w}" height="{self.h}" '
                    f'viewBox="0 0 {self.w} {self.h}">\n{defs}\n{body}\n</svg>\n')


# ---- primitives in the game's style -------------------------------------------------------------------------------

def texture(s, x, y, w, h, base="#3b2a16", filt="marble"):
    s.rect(x, y, w, h, base)
    s.add(f'<rect x="{x}" y="{y}" width="{w}" height="{h}" filter="url(#{filt})" opacity="0.85"/>')


def frame(s, x, y, w, h, player=RED_PLAYER, base="#3b2a16"):
    """A window: textured stone, gold bevel, the player's colour band (as bitmapBorder's player colours)."""
    s.rect(x, y, w, h, "#0c0703")
    texture(s, x + 2, y + 2, w - 4, h - 4, base)
    s.rect(x + 2.5, y + 2.5, w - 5, h - 5, "none", "url(#gold)", 3)
    s.rect(x + 6, y + 6, w - 12, h - 12, "none", player, 3)
    s.rect(x + 8.5, y + 8.5, w - 17, h - 17, "none", GOLD_DARK, 1)


def sunken(s, x, y, w, h):
    s.rect(x, y, w, h, "url(#sunken)", GOLD_DARK, 1)


def button(s, x, y, w, h, label, state="normal", size=13):
    fill = {"normal": "url(#btn)", "on": "url(#btnOn)", "disabled": "#2c2218"}[state]
    s.rect(x, y, w, h, "#0c0703")
    s.rect(x + 1.5, y + 1.5, w - 3, h - 3, fill, "url(#gold)" if state != "disabled" else "#5a4a30", 2)
    s.line(x + 4, y + 4, x + w - 4, y + 4, "#c89a50" if state != "disabled" else "#3a3024", 1)
    color = GOLD_LIGHT if state != "disabled" else DIM
    lines = label.split("\n")
    for i, ln in enumerate(lines):
        s.text(x + w / 2, y + h / 2 + 5 + (i - (len(lines) - 1) / 2) * (size + 2), ln, size, color, "middle", SERIF,
               "bold")


def checkbox(s, x, y, on, disabled=False):
    s.rect(x, y, 22, 18, "#140c04", GOLD if not disabled else "#5a4a30", 1.5)
    if on:
        c = GOLD_LIGHT if not disabled else DIM
        s.add(f'<path d="M{x+4} {y+9} L{x+9} {y+14} L{x+19} {y+3}" stroke="{c}" stroke-width="3" fill="none"/>')


def padlock(s, x, y, color=GOLD):
    s.add(f'<path d="M{x+3} {y+8} V{y+5} A5 5 0 0 1 {x+13} {y+5} V{y+8}" stroke="{color}" stroke-width="2" '
          f'fill="none"/>')
    s.rect(x, y + 8, 16, 11, color, "#0c0703", 1, 1)
    s.rect(x + 7, y + 11, 2, 5, "#0c0703")


def selector(s, x, y, w, value, disabled=False):
    c = GOLD if not disabled else "#5a4a30"
    s.rect(x, y, w, 20, "#140c04", c, 1)
    s.add(f'<path d="M{x+11} {y+4} L{x+4} {y+10} L{x+11} {y+16} Z" fill="{c}"/>')
    s.add(f'<path d="M{x+w-11} {y+4} L{x+w-4} {y+10} L{x+w-11} {y+16} Z" fill="{c}"/>')
    s.text(x + w / 2, y + 15, value, 12, TEXT if not disabled else DIM, "middle")


def slider(s, x, y, n, value):
    for i in range(n):
        on = i <= value
        s.rect(x + i * 13, y, 11, 20, "#d8a840" if on else "#2a1c0c", GOLD_DARK, 1)


def scrollbar(s, x, y, h, pos, frac):
    s.rect(x, y, 16, h, "#140c04", GOLD_DARK, 1)
    for yy, up in ((y, True), (y + h - 16, False)):
        s.rect(x, yy, 16, 16, "url(#btn)", GOLD, 1)
        p = f"M{x+4} {yy+11} L{x+8} {yy+5} L{x+12} {yy+11} Z" if up else f"M{x+4} {yy+5} L{x+8} {yy+11} L{x+12} {yy+5} Z"
        s.add(f'<path d="{p}" fill="{GOLD_LIGHT}"/>')
    track = h - 32
    kh = max(18, track * frac)
    ky = y + 16 + (track - kh) * pos
    s.rect(x + 1, ky, 14, kh, "url(#btnOn)", GOLD, 1)


def diamond(s, x, y):
    s.add(f'<path d="M{x} {y-4} L{x+4} {y} L{x} {y+4} L{x-4} {y} Z" fill="{GOLD}"/>')


def marker(s, x, y, n):
    s.add(f'<circle cx="{x}" cy="{y}" r="10" fill="{NOTE}" stroke="#003040" stroke-width="2"/>')
    s.text(x, y + 4, str(n), 12, "#002028", "middle", SANS, "bold")


def wrap(text, width_chars):
    out, cur = [], ""
    for word in text.split():
        if len(cur) + len(word) + 1 > width_chars and cur:
            out.append(cur)
            cur = word
        else:
            cur = (cur + " " + word).strip()
    if cur:
        out.append(cur)
    return out


def popup(s, x, y, w, title, lines, player=RED_PLAYER):
    """The game's right-click information popup (no buttons, closes on release)."""
    body = []
    for ln in lines:
        body += wrap(ln, int(w / 7.2)) if ln else [""]
    h = 58 + len(body) * 17
    frame(s, x, y, w, h, player)
    s.text(x + w / 2, y + 32, title, 15, HEAD, "middle", SERIF, "bold")
    for i, ln in enumerate(body):
        s.text(x + w / 2, y + 54 + i * 17, ln, 12, TEXT, "middle")
    return h


# ---- backdrops ---------------------------------------------------------------------------------------------------

def adventure_backdrop(s, w, h):
    texture(s, 0, 0, w, h, "#24381a", "grass")
    # map cells (32 px), a few objects as plain shapes
    for gx in range(0, w - 200, 32):
        s.line(gx, 0, gx, h - 48, "#1c2c14", 0.5)
    for gy in range(0, h - 48, 32):
        s.line(0, gy, w - 200, gy, "#1c2c14", 0.5)
    for (ox, oy, ow, oh, c) in ((96, 128, 96, 64, "#5a5a5a"), (320, 256, 64, 64, "#2a5a8a"), (480, 96, 128, 96,
                                                                                              "#6a4a2a")):
        s.rect(ox, oy, ow, oh, c, "#000", 1, 4, 'opacity="0.7"')
    # right panel: minimap, hero/town lists, buttons
    texture(s, w - 200, 0, 200, h, "#3b2a16")
    s.rect(w - 194, 6, 144, 144, "#1a2a10", GOLD_DARK, 2)
    for i in range(5):
        s.rect(w - 194, 160 + i * 32, 48, 30, "#4a3a2a", GOLD_DARK, 1)
        s.rect(w - 54, 160 + i * 32, 48, 30, "#4a3a2a", GOLD_DARK, 1)
    for i in range(7):
        s.rect(w - 140, 160 + i * 23, 78, 20, "url(#btn)", GOLD_DARK, 1)
    s.rect(0, h - 48, w - 200, 48, "#2a1c0c", GOLD_DARK, 1)
    s.rect(0, h - 22, w, 22, "#1a1208", GOLD_DARK, 1)


def battle_backdrop(s, w, h):
    texture(s, 0, 0, w, h, "#3a4a22", "grass")
    import math
    r = 22
    for row in range(11):
        for col in range(15):
            cx = 60 + col * 44 + (22 if row % 2 else 0)
            cy = 110 + row * 38
            pts = " ".join(f"{cx + r * math.cos(math.radians(a)):.1f},{cy + r * math.sin(math.radians(a)):.1f}"
                           for a in range(30, 390, 60))
            s.add(f'<polygon points="{pts}" fill="none" stroke="#000" stroke-opacity="0.35" stroke-width="1"/>')
    for (x, y, c) in ((84, 150, "#b03020"), (84, 302, "#b03020"), (700, 188, "#2040b0"), (700, 340, "#2040b0")):
        s.add(f'<ellipse cx="{x}" cy="{y}" rx="18" ry="26" fill="{c}" opacity="0.8"/>')
    s.rect(0, h - 44, w, 44, "#2a1c0c", GOLD_DARK, 1)
    for i in range(8):
        s.rect(4 + i * 50, h - 40, 46, 36, "url(#btn)", GOLD_DARK, 1)


def lobby_backdrop(s, w, h):
    texture(s, 0, 0, w, h, "#2a1c10")


# ---- the settings window -------------------------------------------------------------------------------------------

TABS = ["Game", "Graphics", "Interface", "Adventure map", "Combat", "Town", "Sound", "Network", "Game rules",
        "Advanced"]


def option_rows(s, x, y, w, rows, row_h, hover=None, marks=None):
    """rows: ("head", text) | (label, kind, value, changed, extra); kind: check, sel, slider, lock, text."""
    for i, r in enumerate(rows):
        yy = y + i * row_h
        if r[0] == "head":
            s.text(x + 4, yy + row_h - 9, T(r[1]), 13, HEAD, "start", SERIF, "bold")
            s.line(x + 4, yy + row_h - 4, x + w - 4, yy + row_h - 4, GOLD_DARK, 1)
            continue
        label, kind, value, changed = r[:4]
        disabled = kind in ("lock", "dis")
        if hover == i:
            s.rect(x, yy + 1, w, row_h - 2, "#5a3e18", GOLD, 1, 2, 'opacity="0.8"')
        if changed:
            diamond(s, x + 8, yy + row_h / 2)
        s.text(x + 18, yy + row_h / 2 + 5, T(label), 12, TEXT if not disabled else DIM)
        cy = yy + (row_h - 20) / 2
        if kind == "check":
            checkbox(s, x + w - 30, cy + 1, value)
        elif kind == "dis":
            checkbox(s, x + w - 30, cy + 1, value, True)
        elif kind == "sel":
            selector(s, x + w - 158, cy, 150, T(value))
        elif kind == "slider":
            slider(s, x + w - 138, cy, 10, value)
        elif kind == "lock":
            padlock(s, x + w - 58, cy)
            s.text(x + w - 8, cy + 15, value, 12, GOLD, "end", SANS, "bold")


def settings_window(s, x, y, w, h, active, title, rows=None, scroll=(0.0, 1.0), hover=None, hint="", tabs_w=150,
                    row_h=28, hint_panel=None, only_tab=None, player=RED_PLAYER):
    frame(s, x, y, w, h, player)
    s.text(x + w / 2, y + 36, T(title), 20, HEAD, "middle", SERIF, "bold")
    tx, ty = x + 16, y + 50
    tabs = TABS if only_tab is None else [only_tab]
    for i, t in enumerate(tabs):
        on = t == active
        button(s, tx, ty + i * 32, tabs_w, 28, T(t), "on" if on else "normal", 13)
        if on:
            s.add(f'<path d="M{tx+tabs_w} {ty+i*32+6} L{tx+tabs_w+8} {ty+i*32+14} L{tx+tabs_w} {ty+i*32+22} Z" '
                  f'fill="{GOLD}"/>')
    px = tx + tabs_w + 12
    pw = w - (px - x) - 16 - (hint_panel[0] + 12 if hint_panel else 0)
    hint_y = y + h - 46
    if rows is not None:
        s.text(px + 4, ty + 18, T(active), 16, HEAD, "start", SERIF, "bold")
        changed = sum(1 for r in rows if r[0] != "head" and r[3])
        s.text(px + pw - 4, ty + 17, T("{n} changed from the defaults").replace("{n}", str(changed)) if changed
               else T("all at the defaults"), 11,
               DIM, "end")
        list_y, list_h = ty + 28, hint_y - 64 - (ty + 28)
        visible = int(list_h // row_h)
        sunken(s, px, list_y, pw, visible * row_h + 4)
        first = int(round(scroll[0] * max(0, len(rows) - visible)))
        shown = rows[first:first + visible]
        hv = None if hover is None else hover - first
        option_rows(s, px + 2, list_y + 2, pw - 24, shown, row_h, hv)
        if len(rows) > visible:
            scrollbar(s, px + pw - 19, list_y + 2, visible * row_h, scroll[0], visible / len(rows))
        by = hint_y - 56
        button(s, px + pw - 216, by, 100, 48, T("Defaults"))
        button(s, px + pw - 106, by, 100, 48, T("Return"))
        s.text(px + 4, by + 20, "◆ " + T("differs from the default"), 11, GOLD)
        s.text(px + 4, by + 38, T("Right-click an option: full hint"), 11, DIM)
    # the hint bar (the game's status bar)
    sunken(s, x + 16, hint_y, w - 32, 28)
    s.text(x + w / 2, hint_y + 19, hint, 12, TEXT, "middle")
    if hint_panel:
        hw, htitle, hlines = hint_panel
        hx = x + w - 16 - hw
        sunken(s, hx, ty, hw, hint_y - 12 - ty)
        s.text(hx + hw / 2, ty + 24, htitle, 15, HEAD, "middle", SERIF, "bold")
        yy = ty + 50
        for ln in hlines:
            color = TEXT
            if ln.startswith("!"):
                ln, color = ln[1:], GOLD
            for part in wrap(ln, int(hw / 7.4)) if ln else [""]:
                s.text(hx + 12, yy, part, 12, color)
                yy += 17
    return px, pw


# ---- option lists used by the mock-ups -----------------------------------------------------------------------------

INTERFACE_ROWS = [
    ("head", "General"),
    ("Language", "sel", "English", False),
    ("Show the intro video", "check", True, False),
    ("Keep the cursor in the window", "check", True, True),
    ("Double-click picks in lists", "check", True, True),
    ("Dark transitions between screens", "check", False, False),
    ("Resource numbers: 123,456K", "check", True, True),
    ("System menu in the main menu", "check", False, False),
    ("head", "Windows"),
    ("Extended hero screen", "check", True, True),
    ("Extended level-up window", "check", True, True),
    ("Extended spell book", "check", True, True),
    ("Spell details on right-click", "check", True, True),
    ("Extended spell scroll", "check", True, True),
    ("Extended hero meeting", "check", True, True),
    ("Quick army management", "sel", "Off", False),
    ("Text input: copy and paste", "check", True, True),
    ("head", "Scenario list"),
    ("Extended scenario list", "check", True, True),
    ("Map folders", "check", True, True),
    ("Show map play time", "check", True, True),
    ("Maps over 5000 in a folder", "check", True, True),
    ("Rename random maps", "check", False, False),
    ("head", "Colours"),
    ("Adventure coordinates", "sel", "Cyan", False),
    ("Combat coordinates", "sel", "Black", False),
]

COMBAT_ROWS = [
    ("head", "As in the battle's options window"),
    ("Show the hex grid", "check", True, True),
    ("Movement shadow", "check", True, False),
    ("Cursor shadow", "check", False, False),
    ("Animation speed", "sel", "Fast", True),
    ("Creature info", "sel", "Full", False),
    ("Auto-combat: creatures, spells, catapult...", "sel", "All", False),
    ("head", "Panels"),
    ("Quick spell panel (left)", "check", True, True),
    ("Turn queue panel (right)", "check", True, True),
    ("Queue shows hex instead of number", "check", False, False),
    ("Always show the heroes' info", "check", True, True),
    ("head", "Information"),
    ("Hit points under the cursor", "check", True, True),
    ("Move order under the cursor", "check", True, True),
    ("Hex coordinates under the cursor", "check", False, False),
    ("Keep right-click text box open", "check", True, True),
    ("Real kills (no summoned)", "check", True, True),
    ("Cursor shadow always on", "check", False, False),
    ("head", "Animation"),
    ("Turbo animations", "check", True, True),
    ("Kill colour: all / some", "sel", "Green / Red", False),
]

RULE_ROWS = [
    ("head", "Growth"),
    ("Month of the Plague", "lock", "ON", False),
    ("Double-growth months", "check", False, True),
    ("Random +5 weekly growth", "check", True, False),
    ("head", "Overflow fixes"),
    ("Resources stop at 2^31-1", "check", True, True),
    ("Primary skills stop at 127", "check", True, True),
    ("Creature counts stop at 32767", "check", True, True),
    ("head", "Map and heroes"),
    ("Movement fixes", "check", True, True),
    ("Admiral's Hat fix", "lock", "ON", True),
    ("Heroes may not share a cell", "check", False, False),
    ("Tavern: only hireable heroes", "check", True, True),
    ("Event cancel-after-visit fix", "check", True, True),
    ("Naga Bank gives sulfur", "check", False, False),
    ("head", "Combat"),
    ("Arrow towers' armour fix", "check", True, True),
    ("Earthquake kills no tower stack", "check", True, True),
    ("Enchanters check every stack", "check", False, False),
    ("Anchor hex fix", "check", True, True),
    ("head", "Computer players"),
    ("No AI cheats (fly, portal)", "check", True, True),
    ("AI necromancy as the player's", "check", True, True),
    ("AI respects Magic Mirror", "check", True, True),
]

GAME_TAB_NOTE = "The original's System Options page, unchanged (positions as in SysOpBck)"


# ---- mock-ups ----------------------------------------------------------------------------------------------------

def game_page(s, ox, oy):
    """The original system options window's controls at their own coordinates (ox, oy = the window's origin)."""
    def t(x, y, txt, color=HEAD, size=13, anchor="middle"):
        s.text(ox + x, oy + y, txt, size, color, anchor, SERIF if color == HEAD else SANS,
               "bold" if color == HEAD else "normal")
    for (y, txt) in ((70, "Hero Speed"), (136, "Enemy Speed"), (202, "Map Scroll Speed"), (268, "Video Quality"),
                     (353, "Music Volume"), (420, "Effects Volume")):
        t(122, y, txt)
    for (y, xs, ws, labels, sel) in ((77, (28, 76, 124, 172), 46, ("1", "2", "3", "J"), 2),
                                     (144, (28, 76, 124, 172), 46, ("1", "2", "3", "0"), 1),
                                     (210, (28, 92, 156), 62, ("Slow", "Med", "Fast"), 2),
                                     (276, (28, 124), 94, ("High", "Low"), 0)):
        for i, x in enumerate(xs):
            button(s, ox + x, oy + y, ws, 32, labels[i], "on" if i == sel else "normal", 12)
    slider_y = ((359, 6), (425, 8))
    for (y, v) in slider_y:
        for i in range(10):
            s.rect(ox + 29 + i * 19, oy + y, 18, 36, "#d8a840" if i <= v else "#2a1c0c", GOLD_DARK, 1)
    for k, lab in enumerate(("Show Movement Path", "Show Hero Move Reminder", "Quick Combat", "Video Subtitles",
                             "Town Building Outlines", "Spell Book Animation")):
        checkbox(s, ox + 248, oy + 58 + 32 * k, k in (0, 1, 3, 4))
        t(282, 72 + 32 * k, lab, TEXT, 12, "start")
    for (x, y, lab) in ((246, 298, "Load"), (357, 298, "Save"), (246, 357, "Restart"), (357, 357, "Main\nMenu"),
                        (246, 415, "Quit"), (357, 415, "Return")):
        button(s, ox + x, oy + y, 100, 48, lab)


def mock_options_game_800(out):
    s = Svg(800, 600)
    adventure_backdrop(s, 800, 600)
    x, y, w, h = 60, 30, 680, 540
    settings_window(s, x, y, w, h, "Game", "System Options", rows=None,
                    hint="Hero speed, enemy speed, scrolling, video, volumes: the original's options")
    # the original page: its window origin so that its controls land in the page area
    game_page(s, x + 158, y + 30)
    marker(s, x + 30, y + 68, 1)
    marker(s, x + 200, y + 70, 2)
    marker(s, x + 640, y + 520, 3)
    s.save(os.path.join(out, "options-game-800.svg"))


def mock_options_interface_800(out):
    s = Svg(800, 600)
    adventure_backdrop(s, 800, 600)
    x, y, w, h = 60, 30, 680, 540
    hover = 12
    settings_window(s, x, y, w, h, "Interface", "Settings", INTERFACE_ROWS, scroll=(0.45, 1), hover=hover,
                    hint="Right-click a spell in the spell book shows its damage, duration and cost (SoD_SP)")
    popup(s, 330, 300, 380, "Spell details on right-click",
          ["Right-clicking a spell in the hero's spell book shows extra details: damage or effect at the hero's "
           "power, duration and cost.", "",
           "Default: off (the original).", "Imported from SoD_SP.ini: SpellDetails = 1.",
           "Applies at once."])
    marker(s, 68, 205, 1)
    marker(s, 232, 125, 2)
    marker(s, 728, 200, 3)
    marker(s, 318, 300, 4)
    marker(s, 300, 548, 5)
    s.save(os.path.join(out, "options-interface-scroll-800.svg"))


def mock_options_hd(out):
    W, H = 1707, 1067
    s = Svg(W, H)
    adventure_backdrop(s, W, H)
    w, h = 1120, 780
    x, y = (W - 200 - w) // 2 + 40, (H - h) // 2 - 10
    settings_window(s, x, y, w, h, "Combat", "Settings", COMBAT_ROWS, scroll=(0, 1), hover=9, tabs_w=190, row_h=30,
                    hint="The right side of the battle shows the next creatures to move",
                    hint_panel=(320, "Turn queue panel", [
                        "The right side of the battle window shows a panel with the order in which the creatures "
                        "will move next.", "",
                        "!Default: off (the original)",
                        "!Your value: on",
                        "Source: SoD_SP.ini [options] BattleQueuePanel (imported 2026-11-27).", "",
                        "Shared with the battle's options window: a change in either place is the same setting.", "",
                        "Applies at once, also during a battle.",
                        "Display only: has no effect on the game's rules or on other network players."]))
    marker(s, x + 34, y + 186, 1)
    marker(s, x + w - 170, y + 60, 2)
    s.save(os.path.join(out, "options-combat-hd.svg"))


def lobby_screen(s, w, h, rules_rows, hover=None, scroll=0.0, begin_state="normal", req_ok=True, scale=1.0,
                 details=None):
    lobby_backdrop(s, w, h)
    lw = int(386 * scale)
    lh = h - 16
    frame(s, 8, 8, lw, lh, BLUE_PLAYER)
    rx = 8 + lw + 8
    rw = w - rx - 8
    frame(s, rx, 8, rw, lh, BLUE_PLAYER)
    # right: the scenario panel (approximate layout of the original's)
    labels = ["Available\nScenarios", "Random\nMap", "Advanced\nOptions", "Game\nRules"]
    bw = (rw - 40) // 4
    for i, lab in enumerate(labels):
        button(s, rx + 16 + i * (bw + 3), 24, bw, 44, lab, "on" if i == 3 else "normal", 12)
    s.text(rx + rw / 2, 100, "Paragon", 18, HEAD, "middle", SERIF, "bold")
    sunken(s, rx + 16, 110, rw - 32, 110)
    for i, ln in enumerate(wrap("A large map for two to eight players. The author's rules for this map are "
                                "part of the map: see Game Rules.", int((rw - 40) / 7))):
        s.text(rx + 24, 130 + i * 16, ln, 12, TEXT)
    s.text(rx + 20, 244, "Victory: defeat all enemies", 12, TEXT)
    s.text(rx + 20, 262, "Loss: lose all towns and heroes", 12, TEXT)
    s.text(rx + 20, 290, "Map size: XL     Players: 8", 12, TEXT)
    s.text(rx + rw / 2, 324, "Difficulty", 14, HEAD, "middle", SERIF, "bold")
    for i in range(5):
        s.rect(rx + 30 + i * (rw - 60) / 5, 334, (rw - 60) / 5 - 6, 40, "url(#btnOn)" if i == 1 else "url(#btn)",
               GOLD_DARK, 1)
    # the map requirements box (new)
    s.text(rx + rw / 2, 404, "Map requirements", 14, HEAD, "middle", SERIF, "bold")
    sunken(s, rx + 16, 412, rw - 32, 96)
    s.text(rx + 26, 432, "Rules set by the map: 2 (locked)", 12, GOLD)
    s.text(rx + 26, 452, "Required mods:", 12, TEXT)
    mods = [("Paragon Objects 1.2", True), ("Paragon Balance 2.0", req_ok)]
    for i, (m, ok) in enumerate(mods):
        s.text(rx + 40, 472 + i * 18, ("✔ " if ok else "✖ ") + m + ("" if ok else "  (you have 1.4)"), 12,
               "#80e080" if ok else "#ff6050")
    button(s, rx + 30, h - 76, 130, 48, "Begin", begin_state, 15)
    button(s, rx + rw - 160, h - 76, 130, 48, "Back", "normal", 15)
    # left: the game rules page
    s.text(8 + lw / 2, 42, "Game Rules", 20, HEAD, "middle", SERIF, "bold")
    s.text(24, 72, "Preset", 12, HEAD, "start", SANS, "bold")
    selector(s, 80, 58, lw - 90, "Custom (from your settings)")
    list_y = 88
    row_h = 26
    list_h = lh - 140
    visible = int(list_h // row_h)
    sunken(s, 20, list_y, lw - 24, visible * row_h + 4)
    first = int(round(scroll * max(0, len(rules_rows) - visible)))
    hv = None if hover is None else hover - first
    option_rows(s, 22, list_y + 2, lw - 48, rules_rows[first:first + visible], row_h, hv)
    if len(rules_rows) > visible:
        scrollbar(s, lw - 17 + 8 - 6, list_y + 2, visible * row_h, scroll, visible / len(rules_rows))
    if details:
        dy = 530
        s.text(rx + rw / 2, dy, details[0], 15, HEAD, "middle", SERIF, "bold")
        sunken(s, rx + 16, dy + 10, rw - 32, h - 120 - dy)
        yy = dy + 32
        for ln in details[1:]:
            for part in wrap(ln, int((rw - 50) / 7.2)) if ln else [""]:
                s.text(rx + 28, yy, part, 12, GOLD if ln.startswith("Default") else TEXT)
                yy += 17
    s.text(24, list_y + visible * row_h + 24, "Sent to every player; saved with the game.", 11, DIM)
    return rx, rw


def mock_lobby_800(out):
    s = Svg(800, 600)
    lobby_screen(s, 800, 600, RULE_ROWS, hover=1)
    popup(s, 120, 150, 360, "Month of the Plague: on", [
        "Locked by the map \"Paragon\": the map's author keeps the plague for every game on this map.",
        "", "Your setting (off) is not used for this game.",
        "The lock is saved with the game."], BLUE_PLAYER)
    marker(s, 300, 118, 1)
    marker(s, 108, 150, 2)
    marker(s, 784, 46, 3)
    marker(s, 784, 400, 4)
    s.save(os.path.join(out, "lobby-rules-locked-800.svg"))


def mock_lobby_missing_800(out):
    s = Svg(800, 600)
    lobby_screen(s, 800, 600, RULE_ROWS, begin_state="disabled", req_ok=False)
    w, h = 440, 250
    x, y = (800 - w) // 2, (600 - h) // 2 - 20
    frame(s, x, y, w, h, BLUE_PLAYER)
    lines = ["This map needs a mod you do not have:", "",
             "Paragon Balance 2.0  (you have 1.4)", "",
             "The game cannot start without it. Install the mod's version 2.0 or newer, or choose another map."]
    yy = y + 40
    for ln in lines:
        for part in wrap(ln, 52) if ln else [""]:
            s.text(x + w / 2, yy, part, 13, GOLD if "Paragon" in part else TEXT, "middle")
            yy += 18
    button(s, x + w / 2 - 110, y + h - 66, 100, 44, "Details")
    button(s, x + w / 2 + 10, y + h - 66, 100, 44, "OK")
    marker(s, x - 12, y + 70, 1)
    marker(s, 404, 520, 2)
    s.save(os.path.join(out, "lobby-missing-mod-800.svg"))


def mock_lobby_hd(out):
    W, H = 1707, 1067
    s = Svg(W, H)
    texture(s, 0, 0, W, H, "#1a1209")
    # the lobby stays a 800x600 screen in the original's coordinates, centred (HD's own approach),
    # with the rules page given more room on the left only when the screen is wide enough.
    ox, oy = (W - 1100) // 2, (H - 800) // 2
    s.add(f'<g transform="translate({ox},{oy})">')
    sub = Svg(1100, 800)
    lobby_screen(sub, 1100, 800, RULE_ROWS, scale=1.55, hover=10, details=[
        "Admiral's Hat fix",
        "Boarding and leaving a boat with the Admiral's Hat no longer gives endless movement (SoD_SP AdmiralBugFix).", "",
        "Default: off (the original)", "Locked on by the map \"Paragon\".",
        "Applies to single player and network games alike."])
    s.parts += sub.parts
    s.add("</g>")
    marker(s, ox - 14, oy + 60, 1)
    s.save(os.path.join(out, "lobby-rules-hd.svg"))


def mock_battle_options_800(out):
    s = Svg(800, 600)
    battle_backdrop(s, 800, 600)
    x, y, w, h = 159, 60, 481, 487
    frame(s, x, y, w, h)
    s.text(x + w / 2, y + 40, "Combat Options", 20, HEAD, "middle", SERIF, "bold")
    for k, lab in enumerate(("View Hex Grid", "Movement Shadow", "Cursor Shadow", "Spell Book Animation")):
        checkbox(s, x + 26, y + 58 + 33 * k, k < 2)
        s.text(x + 58, y + 72 + 33 * k, lab, 12, TEXT)
    for k, lab in enumerate(("Creatures", "Spells", "Catapult", "Ballista", "First Aid Tent")):
        checkbox(s, x + 248, y + 86 + 30 * k, k != 1)
        s.text(x + 280, y + 100 + 30 * k, lab, 12, TEXT)
    s.text(x + 360, y + 72, "Auto-Combat Options", 13, HEAD, "middle", SERIF, "bold")
    s.text(x + 122, y + 218, "Animation Speed", 13, HEAD, "middle", SERIF, "bold")
    for i, lab in enumerate(("Slow", "Med", "Fast")):
        button(s, x + 28 + i * 64, y + 225, 62, 32, lab, "on" if i == 2 else "normal", 12)
    s.text(x + 360, y + 268, "Creature Info", 13, HEAD, "middle", SERIF, "bold")
    for k, lab in enumerate(("All Statistics", "Spells Only")):
        checkbox(s, x + 248, y + 283 + 30 * k, k == 0)
        s.text(x + 280, y + 297 + 30 * k, lab, 12, TEXT)
    for (yy, lab, v) in ((297, "Music Volume", 5), (363, "Effects Volume", 7)):
        s.text(x + 122, y + yy, lab, 13, HEAD, "middle", SERIF, "bold")
        for i in range(10):
            s.rect(x + 29 + i * 19, y + yy + 6, 18, 36, "#d8a840" if i <= v else "#2a1c0c", GOLD_DARK, 1)
    button(s, x + 246, y + 359, 100, 48, "Default")
    button(s, x + 357, y + 359, 100, 48, "Return")
    # the mod version's addition: one strip under the original's content (the window is 56 px taller)
    s.line(x + 20, y + 420, x + w - 20, y + 420, GOLD_DARK, 1)
    button(s, x + 26, y + 428, w - 52, 40, "More combat settings (turn queue, quick spells, hit points...)",
           "normal", 13)
    marker(s, x - 14, y + 448, 1)
    s.save(os.path.join(out, "battle-options-800.svg"))


def mock_battle_settings_800(out):
    s = Svg(800, 600)
    battle_backdrop(s, 800, 600)
    x, y, w, h = 60, 30, 680, 540
    settings_window(s, x, y, w, h, "Combat", "Combat Settings", COMBAT_ROWS, scroll=(0.55, 1), hover=10,
                    only_tab="Combat",
                    hint="Same values as on the Combat tab of the settings; changes apply to this battle at once")
    marker(s, 68, 98, 1)
    s.save(os.path.join(out, "battle-settings-800.svg"))


def mock_rules_ingame_800(out):
    s = Svg(800, 600)
    adventure_backdrop(s, 800, 600)
    x, y, w, h = 60, 30, 680, 540
    rows = [r if r[0] == "head" or r[1] == "lock" else (r[0], "dis", r[2], r[3]) for r in RULE_ROWS]
    settings_window(s, x, y, w, h, "Game rules", "Settings", rows, scroll=(0, 1),
                    hint="The rules were fixed when this game was created; they are saved with it")
    marker(s, 300, 116, 1)
    s.save(os.path.join(out, "options-rules-ingame-800.svg"))


RU = {
    "Settings": "Настройки", "Game": "Игра", "Graphics": "Графика", "Interface": "Интерфейс",
    "Adventure map": "Карта", "Combat": "Бой", "Town": "Город", "Sound": "Звук", "Network": "Сеть",
    "Game rules": "Правила игры", "Advanced": "Дополнительно", "Defaults": "Сброс", "Return": "Назад",
    "differs from the default": "отличается от умолчания",
    "Right-click an option: full hint": "Правый щелчок: полная подсказка",
    "{n} changed from the defaults": "изменено: {n}", "all at the defaults": "всё по умолчанию",
    "General": "Общие", "Language": "Язык", "Auto (Russian)": "Авто (русский)",
    "Show the intro video": "Показывать вступительное видео",
    "Keep the cursor in the window": "Не выпускать курсор из окна",
    "Double-click picks in lists": "Выбор в списках двойным щелчком",
    "Dark transitions between screens": "Тёмные переходы между экранами",
    "Resource numbers: 123,456K": "Ресурсы в виде 123 456K",
    "System menu in the main menu": "Системное меню в главном меню",
    "Windows": "Окна", "Extended hero screen": "Расширенный экран героя",
    "Extended level-up window": "Расширенное окно нового уровня",
    "Extended spell book": "Расширенная книга заклинаний",
    "Spell details on right-click": "Подробности заклинания по ПКМ",
    "Extended spell scroll": "Расширенный свиток заклинания",
    "Extended hero meeting": "Расширенный обмен героев",
    "Quick army management": "Быстрое управление армией", "Off": "Выкл.",
    "Text input: copy and paste": "Ввод текста: копирование и вставка",
    "Scenario list": "Список сценариев", "Extended scenario list": "Расширенный список сценариев",
    "Map folders": "Папки карт", "Show map play time": "Время игры на карте",
    "Maps over 5000 in a folder": "Больше 5000 карт в папке", "Rename random maps": "Переименование случайных карт",
    "Colours": "Цвета", "Adventure coordinates": "Координаты на карте", "Combat coordinates": "Координаты в бою",
    "Cyan": "Голубой", "Black": "Чёрный",
}


def mock_options_interface_ru_800(out):
    global LANG
    LANG = RU
    rows = [("Language", "sel", "Auto (Russian)", False) if r[0] == "Language" else r for r in INTERFACE_ROWS]
    s = Svg(800, 600)
    adventure_backdrop(s, 800, 600)
    settings_window(s, 60, 30, 680, 540, "Interface", "Settings", rows, scroll=(0, 1), hover=1,
                    hint="Язык игры по умолчанию; недостающие тексты берутся из английского")
    marker(s, 232, 140, 1)
    s.save(os.path.join(out, "options-interface-ru-800.svg"))
    LANG = {}


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(here, "..", "..", "docs", "settings-ui")
    os.makedirs(out, exist_ok=True)
    for f in (mock_options_game_800, mock_options_interface_800, mock_options_hd, mock_rules_ingame_800,
              mock_lobby_800, mock_lobby_missing_800, mock_lobby_hd, mock_battle_options_800,
              mock_battle_settings_800, mock_options_interface_ru_800):
        f(out)
    print("written to", os.path.abspath(out))


if __name__ == "__main__":
    main()

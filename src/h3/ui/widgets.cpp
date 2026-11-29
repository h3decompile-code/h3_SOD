#include "h3/ui/widgets.h"

#include <algorithm>
#include <cstring>

#include "h3/ui/sprite.h"

namespace h3::ui {

namespace {
constexpr int kButtonRepeatTimer = 2;  // g_timers slot 2: the button's auto-repeat
// The creature sprite's walk-boundary sequences (H3API eCreatureAnimation START_MOVING / STOP_MOVING).
constexpr int kSeqPreWalk = 20, kSeqPostWalk = 21;
}  // namespace

void SetPlayerPaletteColors(res::Palette16& pal, const res::Palette16& players, int player) {
    std::memcpy(pal.data() + 224, players.data() + player * 32, 32 * sizeof(uint16_t));
}

void SetPlayerPaletteColors(res::Palette888& pal, const res::Palette888& players, int player) {
    std::memcpy(pal.data() + 224 * 3, players.data() + player * 32 * 3, 32 * 3);
}

// ---- Border ----

int Border::Main(Message& msg) {
    if (sleepCount > 0) return 0;
    if (!(status & kStActive)) {
        if (msg.id == kMsgWidget) return Widget::Main(msg);
        return 0;
    }
    const bool disabled = (status & kStDisabled) != 0;
    switch (msg.id) {
    case kMsgLeftDown:
        if (disabled) break;
        [[fallthrough]];
    case kMsgRightDown: {
        const int16_t mx = static_cast<int16_t>(msg.codeX - parent->x);
        const int16_t my = static_cast<int16_t>(msg.codeY - parent->y);
        if (!Hit(mx, my)) return 0;
        if (msg.id == kMsgRightDown) {
            msg.qualifier = kModRight;
            msg.codeX = kEvRightSelect;
        } else {
            status |= kStSelected;
            msg.codeX = kEvSelect;
        }
        if (HandleClick(true, msg.id == kMsgRightDown)) return 1;
        msg.id = kMsgWidget;
        msg.codeY = id;
        return 2;
    }
    case kMsgLeftUp:
        if (disabled) break;
        [[fallthrough]];
    case kMsgRightUp:
        if (status & kStSelected) {
            status = static_cast<int16_t>(status & ~kStSelected);
            if (HandleClick(false, msg.id == kMsgRightUp)) return 1;
            msg.id = kMsgWidget;
            msg.codeX = kEvDeselect;
            msg.codeY = id;
            return 2;
        }
        return 0;
    default:
        break;
    }
    return Widget::Main(msg);
}

void ColoredBorderFrame::Draw() const {
    if (colorize)
        ui.Screen().Colorize(ScreenX(), ScreenY(), width, height, static_cast<uint16_t>(color));
    else
        ui.Screen().FrameRect(ScreenX(), ScreenY(), width, height, static_cast<uint16_t>(color));
}

int ColoredBorderFrame::Main(Message& msg) {
    if (sleepCount > 0) return 0;
    if (!(status & kStActive)) {
        if (msg.id == kMsgWidget) return Border::Main(msg);
        return 0;
    }
    if (msg.id == kMsgWidget) {
        switch (msg.codeX) {
        case kCmdSetColor:
            if (msg.codeY == id) {
                color = msg.extra & 0xffff;
                return 1;
            }
            break;
        case kCmdSetColorize:
            if (msg.codeY == id) {
                colorize = msg.extra != 0;
                return 1;
            }
            break;
        }
    }
    return Border::Main(msg);
}

// ---- BitmapBorder ----

BitmapBorder::BitmapBorder(Ui& u, int x0, int y0, int w, int h, int id0, const char* img, int style0)
    : Border(u, x0, y0, w, h, id0, style0) {
    image = img ? ui.GetBitmap816(img) : nullptr;
}

BitmapBorder::~BitmapBorder() {
    if (image) ui.Dispose(image);
}

void BitmapBorder::Draw() const {
    if (image) DrawPcx8(image->pcx, 0, 0, width, height, ui.Screen(), ScreenX(), ScreenY(), true);
}

void BitmapBorder::SetImage(const char* name) {
    if (image) {
        if (std::strcmp(image->Name(), name) == 0) return;
        ui.Dispose(image);
    }
    image = ui.GetBitmap816(name);
}

void BitmapBorder::SetPalette(const char* name) {
    if (!image) return;
    if (res::Palette565Resource* p = res::LoadPalette565(*ui.res, name)) {
        Pcx8SetPalette(image->pcx, p->colors);  // bitmapBorder::main: Bitmap816::SetPalette GOG 0x44fe40
        ui.Dispose(p);
    }
}

void BitmapBorder::SetPlayerColors(int player) {
    SetPlayerPaletteColors(image->pcx.pal16, *ui.playerPalette, player);
    SetPlayerPaletteColors(image->pcx.pal888, *ui.playerPalette24, player);
}

int BitmapBorder::Main(Message& msg) {
    if (sleepCount > 0) return 0;
    if (!(status & kStActive)) {
        if (msg.id == kMsgWidget) return Border::Main(msg);
        return 0;
    }
    if (msg.id == kMsgWidget && msg.codeY == id) {
        switch (msg.codeX) {
        case kCmdSetPalette: SetPalette(msg.text); return 1;
        case kCmdSetImage: SetImage(msg.text); return 1;
        case kCmdSetPlayerColors: SetPlayerColors(msg.extra); return 1;
        }
    }
    return Border::Main(msg);
}

// ---- BitmapBorder16 ----

BitmapBorder16::BitmapBorder16(Ui& u, int x0, int y0, int w, int h, int id0, const char* img, int style0)
    : Border(u, x0, y0, w, h, id0, style0) {
    image = img ? ui.GetBitmap16(img) : nullptr;
}

BitmapBorder16::~BitmapBorder16() {
    if (image) ui.Dispose(image);
}

namespace {
void DrawPcx16(res::Pcx16Resource& p, int w, int h, Bitmap16& dst, int dx, int dy) {
    Bitmap16 src;
    src.Reference(p.width, p.height, p.width * 2, p.pixels.empty() ? nullptr : p.pixels.data());
    src.Draw(0, 0, w, h, dst, dx, dy, false);
}
}  // namespace

void BitmapBorder16::Draw() const {
    if (image) DrawPcx16(*image, width, height, ui.Screen(), ScreenX(), ScreenY());
}

void BitmapBorder16::Draw2() const {
    if (image) DrawPcx16(*image, width, height, ui.Screen(), x, y);
}

void BitmapBorder16::SetImage(const char* name) {
    if (image) {
        if (std::strcmp(image->Name(), name) == 0) return;
        ui.Dispose(image);
    }
    image = ui.GetBitmap16(name);
}

int BitmapBorder16::Main(Message& msg) {
    if (sleepCount > 0) return 0;
    if (!(status & kStActive)) {
        if (msg.id == kMsgWidget) return Border::Main(msg);
        return 0;
    }
    if (msg.id == kMsgWidget && msg.codeY == id) {
        switch (msg.codeX) {
        case kCmdSetPalette: return 1;
        case kCmdSetImage: SetImage(msg.text); return 1;
        }
    }
    return Border::Main(msg);
}

// ---- TextWidget ----

TextWidget::TextWidget(Ui& u, int x0, int y0, int w, int h, const char* t, const char* fontName, int c, int id0,
                       uint32_t j, int back, int /*style*/)
    : Widget(u, x0, y0, w, h, id0, 8), color(c), backColor(back), justify(j) {
    font = ui.GetFont(fontName);
    if (t) text = t;
}

TextWidget::~TextWidget() {
    if (font) ui.Dispose(font);
}

int TextWidget::Main(Message& msg) {
    if (sleepCount > 0) return 0;
    if (!(status & kStActive)) {
        if (msg.id == kMsgWidget) return Widget::Main(msg);
        return 0;
    }
    const bool disabled = (status & kStDisabled) != 0;
    switch (msg.id) {
    case kMsgWidget:
        switch (msg.codeX) {
        case kCmdSetText:
            if (msg.codeY == id) {
                SetText(msg.text);
                return kConsume;
            }
            break;
        case kCmdSetColor:
            if (msg.codeY == id) {
                color = msg.extra;
                return kConsume;
            }
            break;
        }
        break;
    case kMsgLeftDown:
        if (disabled) return 0;
        [[fallthrough]];
    case kMsgRightDown: {
        if (!(status & kStDrawn)) return 0;
        const int16_t mx = static_cast<int16_t>(msg.codeX - parent->x);
        const int16_t my = static_cast<int16_t>(msg.codeY - parent->y);
        if (!Hit(mx, my)) return 0;
        if (msg.id == kMsgRightDown) {
            msg.qualifier = kModRight;
            msg.codeX = kEvRightSelect;
        } else {
            status |= kStSelected;
            msg.codeX = kEvSelect;
        }
        msg.id = kMsgWidget;
        msg.codeY = id;
        return kForward;
    }
    case kMsgLeftUp:
        if (disabled) return 0;
        [[fallthrough]];
    case kMsgRightUp:
        if (!(status & kStDrawn)) return 0;
        if (status & kStSelected) {
            status = static_cast<int16_t>(status & ~kStSelected);
            if (msg.id == kMsgRightUp) msg.qualifier = kModRight;
            msg.id = kMsgWidget;
            msg.codeX = kEvDeselect;
            msg.codeY = id;
            return kForward;
        }
        return 0;
    }
    return Widget::Main(msg);
}

void TextWidget::DrawText(const char* s, int dx, int dy, int w, int h, int c, uint32_t j, int cursor) const {
    Bitmap16& screen = ui.Screen();
    res::TextSurface surface{reinterpret_cast<uint8_t*>(screen.Map(0, 0)), screen.Pitch()};
    bool hung = false, notReproduced = false;
    font->DrawBoundedString(s, surface, dx, dy, w, h, c, j, cursor, &hung, &notReproduced);
    if (hung || notReproduced) ++ui.textNotReproduced;
}

void TextWidget::Draw() const {
    if (!(status & kStDrawn)) return;
    const int dx = ScreenX(), dy = ScreenY();
    if (backColor) ui.Screen().FillRect(dx, dy, width, height, (*ui.systemPalette)[static_cast<uint8_t>(backColor)]);
    DrawText(text.c_str(), dx, dy, width, height, (status & kStDimmed) ? color + 2 : color, justify, -1);
}

BitmapBackedTextWidget::BitmapBackedTextWidget(Ui& u, int x0, int y0, int w, int h, const char* t, const char* fontName,
                                               const char* back, int c, int id0, uint32_t j, int style0)
    : TextWidget(u, x0, y0, w, h, t, fontName, c, id0, j, 0, style0) {
    image = ui.GetBitmap816(back);
}


void BitmapBackedTextWidget::Draw() const {
    const int bw = std::min(static_cast<int>(image->pcx.width), static_cast<int>(width));
    const int bh = std::min(static_cast<int>(image->pcx.height), static_cast<int>(height));
    DrawPcx8(image->pcx, 0, 0, bw, bh, ui.Screen(), ScreenX(), ScreenY(), false);
    TextWidget::Draw();
}

// ---- IconWidget ----

IconWidget::IconWidget(Ui& u, int x0, int y0, int w, int h, int id0, const char* image, int f, int sequence, bool flip,
                       uint32_t back, int style0)
    : Widget(u, x0, y0, w, h, id0, style0), frame(f), seqId(sequence), flipped(flip),
      backColor(static_cast<uint16_t>(back)) {
    sprite = image ? ui.GetSprite(image) : nullptr;
}

IconWidget::~IconWidget() {
    if (sprite) ui.Dispose(sprite);
}

int IconWidget::Main(Message& msg) {
    if (sleepCount > 0) return 0;
    if (!(status & kStActive)) {
        if (msg.id == kMsgWidget) return Widget::Main(msg);
        return 0;
    }
    const bool disabled = (status & kStDisabled) != 0;
    const int messageId = msg.id;
    switch (messageId) {
    case kMsgWidget:
        if (msg.codeY == id) {
            switch (msg.codeX) {
            case kCmdSetIconName: SetSprite(msg.text); return 1;
            case kCmdSetIconFrame: SetIconFrame(msg.extra & 0xffff); return 1;
            case kCmdSetIconSequence: SetIconSequence(msg.extra & 0xffff); return 1;
            case kCmdSetColor: backColor = static_cast<uint16_t>(msg.extra); return 1;
            case kCmdSetPalette: SetPalette(msg.text); return 1;
            case kCmdSetPlayerColors: SetPlayerColors(msg.extra); return 1;
            }
        }
        if (disabled) return Widget::Main(msg);
        break;
    case kMsgLeftDown:
        if (disabled) return 0;
        [[fallthrough]];
    case kMsgRightDown: {
        const int16_t mx = static_cast<int16_t>(msg.codeX - parent->x);
        const int16_t my = static_cast<int16_t>(msg.codeY - parent->y);
        if (!Hit(mx, my)) return 0;
        if (HandleClick(true, messageId == kMsgRightDown)) return 1;
        if (msg.id == kMsgRightDown) {
            msg.qualifier = kModRight;
            msg.codeX = kEvRightSelect;
        } else {
            status |= kStSelected;
            msg.codeX = kEvSelect;
        }
        msg.id = kMsgWidget;
        msg.codeY = id;
        return 2;
    }
    case kMsgLeftUp:
        if (disabled) return 0;
        [[fallthrough]];
    case kMsgRightUp:
        if (status & kStSelected) {
            status = static_cast<int16_t>(status & ~kStSelected);
            msg.id = kMsgWidget;
            msg.codeX = kEvDeselect;
            msg.codeY = id;
            // The message is already rewritten: the "right" test below sees kMsgWidget (never true).
            if (HandleClick(false, msg.id == kMsgRightUp)) return 1;
            if (msg.id == kMsgRightUp) msg.qualifier = kModRight;
            return 2;
        }
        return 0;
    default:
        if (disabled) return 0;
        break;
    }
    return Widget::Main(msg);
}

void IconWidget::DrawAt(int dx, int dy) const {
    const res::Def& s = *sprite;
    const res::BlendMasks& m = ui.blend;
    Bitmap16& screen = ui.Screen();
    const int sw = static_cast<int>(s.width), sh = static_cast<int>(s.height);
    switch (s.Type()) {
    case kSpriteSprite: SpriteDraw(s, m, seqId, frame, 0, 0, sw, sh, screen, dx, dy, flipped, true); break;
    case kSpriteCreature: SpriteDrawCreature(s, m, seqId, frame, 0, 0, sw, sh, screen, dx, dy, flipped, 0); break;
    case kSpriteAdvObject: SpriteDrawAdvObj(s, m, frame, 0, 0, sw, sh, screen, dx, dy, flipped); break;
    case kSpriteHero: SpriteDrawHero(s, m, seqId, frame, 0, 0, sw, sh, screen, dx, dy, flipped); break;
    case kSpriteTileset: SpriteDrawTile(s, m, frame, 0, 0, sw, sh, screen, dx, dy, flipped, false); break;
    case kSpritePointer: SpriteDrawPointer(s, m, frame, screen, dx, dy, flipped); break;
    case kSpriteInterface: SpriteDrawInterface(s, m, frame, 0, 0, sw, sh, screen, dx, dy, flipped); break;
    case kSpriteCombatHero: SpriteDrawCreature(s, m, seqId, frame, 0, 0, sw, sh, screen, dx, dy, flipped, 0); break;
    }
}

void IconWidget::Draw() const {
    if (!sprite) {  // the original faults here (Ui::faultedDraws)
        ++ui.faultedDraws;
        return;
    }
    int dx = ScreenX(), dy = ScreenY();
    switch (style) {
    case kPlain:
        DrawAt(dx, dy);
        break;
    case kCentered:
        if (static_cast<int>(sprite->width) < width) dx += (width - static_cast<int>(sprite->width)) / 2;
        if (static_cast<int>(sprite->height) + 2 < height) dy += height - static_cast<int>(sprite->height) - 2;
        DrawAt(dx, dy);
        break;
    case kCreature: {
        int sx = 0, sy = 0;
        int sw = static_cast<int>(sprite->width), sh = static_cast<int>(sprite->height);
        const res::DefFrame* f = SpriteFrame(*sprite, 2, 0);  // cs_wait, frame 0: its cropped width and x
        int offX = width / 2 - f->frameW / 2 - f->left;
        int offY = height - 275;
        if (offX < 0) {
            sx = -offX;
            sw += offX;
            offX = 0;
        }
        if (offY < 0) {
            sy = -offY;
            sh += offY;
            offY = 0;
        }
        if (offX + sw > width) sw = width - offX;
        if (offY + sh > height) sh = height - offY;
        SpriteDrawCreature(*sprite, ui.blend, seqId, frame, sx, sy, sw, sh, ui.Screen(), offX + dx, offY + dy, false, 0);
        break;
    }
    }
}

// iconWidget::setIconFrame GOG 0x4eaff0: f % the sequence's frame count. A sequence the DEF lacks has 0 frames: the
// original divides by zero there (a crash, also through iconWidget::main and the random-frame walks); ours keeps the
// frame instead of faulting.
void IconWidget::SetIconFrame(int f) {
    if (!sprite) {  // the NULL sprite's frame count: the original faults (Ui::faultedDraws)
        ++ui.faultedDraws;
        return;
    }
    const int frames = SpriteFrames(*sprite, seqId);
    if (frames == 0) return;
    frame = f % frames;
}

void IconWidget::SetSprite(const char* name) {
    if (sprite) ui.Dispose(sprite);
    sprite = ui.GetSprite(name);
}

void IconWidget::SetPalette(const char* name) {
    if (res::Palette565Resource* p = res::LoadPalette565(*ui.res, name)) {
        SpriteSetPalette(*sprite, p->colors);  // iconWidget::main: CSprite::SetPalette GOG 0x47bb80
        ui.Dispose(p);
    }
}

void IconWidget::SetPlayerColors(int player) {
    SetPlayerPaletteColors(sprite->pal16, *ui.playerPalette, player);
    SetPlayerPaletteColors(sprite->pal888, *ui.playerPalette24, player);
}

void IconWidget::NextRandomFrame(Random& rng) {
    if (!sprite) {  // the NULL sprite's frame count: the original faults (Ui::faultedDraws)
        ++ui.faultedDraws;
        return;
    }
    if (frame + 1 < SpriteFrames(*sprite, seqId)) {
        SetIconFrame(frame + 1);
        return;
    }
    // cs_walk 0, fidget 1, wait 2, wince 3, defend 4, attack 11..13, range 14..16, prewalk 20, postwalk 21.
    int chosen;
    if (seqId == kSeqPreWalk) {
        chosen = 0;
    } else if (seqId == kSeqPostWalk) {
        chosen = postPostWalkSequence;
    } else {
        static const int kList[11][2] = {{0, 65}, {2, 15}, {4, 5}, {1, 5}, {3, 4}, {11, 1},
                                         {12, 1}, {13, 1}, {14, 1}, {15, 1}, {16, 1}};
        do {
            const int roll = rng.Range(1, 100);
            int cumulative = 0;
            unsigned pick = 0;
            for (; pick < 11; ++pick) {
                cumulative += kList[pick][1];
                if (roll <= cumulative) break;
            }
            chosen = kList[pick][0];
        } while (SpriteFrames(*sprite, chosen) <= 0);
        if (chosen == 0 && seqId != 0 && SpriteFrames(*sprite, kSeqPreWalk) > 0) {
            chosen = kSeqPreWalk;
        } else if (chosen != 0 && seqId == 0 && SpriteFrames(*sprite, kSeqPostWalk) > 0) {
            postPostWalkSequence = chosen;
            chosen = kSeqPostWalk;
        }
    }
    SetIconSequence(chosen);
}

void IconWidget::NextRandomSiegeEngineFrame(Random& rng) {
    if (!sprite) {  // the NULL sprite's frame count: the original faults (Ui::faultedDraws)
        ++ui.faultedDraws;
        return;
    }
    if (frame + 1 < SpriteFrames(*sprite, seqId)) {
        SetIconFrame(frame + 1);
        return;
    }
    static const int kList[4][2] = {{2, 94}, {14, 2}, {15, 2}, {16, 2}};
    int chosen;
    do {
        const int roll = rng.Range(1, 100);
        int cumulative = 0;
        unsigned pick = 0;
        for (; pick < 4; ++pick) {
            cumulative += kList[pick][1];
            if (roll <= cumulative) break;
        }
        chosen = kList[pick][0];
    } while (SpriteFrames(*sprite, chosen) <= 0);
    SetIconSequence(chosen);
}

// ---- Button ----

Button::Button(Ui& u, int x0, int y0, int w, int h, int id0, const char* image, int normal, int selected, bool end,
               int hotkey, int style0)
    : Widget(u, x0, y0, w, h, id0, style0), normalFrame(normal), selectedFrame(selected), endDialog(end ? 1 : 0) {
    hotKeys.push_back(hotkey);
    icon = ui.GetSprite(image);
}

Button::~Button() { ui.Dispose(icon); }

void Button::SetPalette(const char* name) {
    if (res::Palette565Resource* p = res::LoadPalette565(*ui.res, name)) {
        SpriteSetPalette(*icon, p->colors);  // button::main: CSprite::SetPalette GOG 0x47bb80
        ui.Dispose(p);
    }
}

void Button::SetPlayerColors(int player) {
    SetPlayerPaletteColors(icon->pal16, *ui.playerPalette, player);
    SetPlayerPaletteColors(icon->pal888, *ui.playerPalette24, player);
}

int Button::Main(Message& msg) {
    if (style == kStyleAutoRepeat && (status & kStSelected)) {
        if (ui.ElapsedSince(ui.timers[kButtonRepeatTimer]) > 0) return Deselect(msg);
    }
    if (sleepCount > 0) return 0;
    if (!(status & kStActive)) {
        if (msg.id != kMsgWidget) return 0;
        return Widget::Main(msg);
    }
    const bool disabled = (status & kStDisabled) != 0;
    switch (msg.id) {
    case kMsgWidget:
        if (msg.codeY != id) break;
        switch (msg.codeX) {
        case kCmdSetPalette: SetPalette(msg.text); return 1;
        case kCmdSetIconName:
            if (icon) ui.Dispose(icon);
            icon = ui.GetSprite(msg.text);
            return 1;
        case kCmdSetText: text = msg.text ? msg.text : ""; return 1;
        case kCmdSetPlayerColors: SetPlayerColors(msg.extra); return 1;
        }
        break;
    case kMsgKeyDown:
        if (disabled) return 0;
        if (!(status & kStDrawn) || (status & kStDimmed)) break;
        for (size_t k = 0; k < hotKeys.size(); ++k)
            if (hotKeys[k] == msg.codeX) return Select(msg);
        return 0;
    case kMsgKeyUp:
        if (disabled) return 0;
        if (!(status & kStDrawn) || (status & kStDimmed)) break;
        for (size_t k = 0; k < hotKeys.size(); ++k)
            if (hotKeys[k] == msg.codeX) return Deselect(msg);
        return 0;
    case kMsgLeftDown: {
        if (disabled) return 0;
        if (!(status & kStDrawn)) break;
        const int16_t mx = static_cast<int16_t>(msg.codeX - parent->x);
        const int16_t my = static_cast<int16_t>(msg.codeY - parent->y);
        if (status & kStDimmed) return 0;
        if (!Hit(mx, my)) return 0;
        Select(msg);
        // The press loop: the button follows the pointer until a button comes up.
        for (;;) {
            if (msg.id == kMsgLeftUp || msg.id == kMsgRightUp) break;
            ui.host->MouseMain(msg);
            if (msg.id == kMsgMouseMove) {
                const int16_t px = static_cast<int16_t>(msg.codeX - parent->x);
                const int16_t py = static_cast<int16_t>(msg.codeY - parent->y);
                if (Hit(px, py)) {
                    if (!(status & kStSelected)) Select(msg);
                } else {
                    Deselect(msg);
                }
            }
            ui.host->ProcessWindowsMessage();
            ui.host->PollSound();
            msg = ui.input->GetEvent();
            if (msg.id == kMsgLeftUp) break;
        }
        if (status & kStSelected) {
            Deselect(msg);
            return 2;
        }
        return 1;
    }
    case kMsgLeftUp:
        if (disabled) return 0;
        if (!(status & kStDrawn)) break;
        if (!(status & kStSelected)) break;
        return Deselect(msg);
    case kMsgRightDown: {
        if (!(status & kStDrawn)) break;
        const int16_t mx = static_cast<int16_t>(msg.codeX - parent->x);
        const int16_t my = static_cast<int16_t>(msg.codeY - parent->y);
        if (!Hit(mx, my)) return 0;
        msg.id = kMsgWidget;
        msg.codeX = kEvRightSelect;
        msg.codeY = id;
        msg.qualifier = kModRight;
        return 2;
    }
    default:
        if (disabled) return 0;
        break;
    }
    return Widget::Main(msg);
}

int Button::Select(Message& msg) {
    status |= kStSelected;
    if (ui.clickSample) ui.host->ClickSound();
    Draw();
    ui.wm->UpdateScreen(ScreenX(), ScreenY(), width, height);
    msg.id = kMsgWidget;
    msg.codeX = kEvSelect;
    msg.codeY = id;
    ui.timers[kButtonRepeatTimer] = ui.Time() + 60;
    ui.buttonLeftRightSave = msg.qualifier & kModMask;
    return 2;
}

int Button::Deselect(Message& msg) {
    if (!(status & kStSelected)) return 0;
    status = static_cast<int16_t>(status & ~kStSelected);
    Draw();
    ui.wm->UpdateScreen(ScreenX(), ScreenY(), width, height);
    msg.id = kMsgWidget;
    msg.codeY = id;
    msg.codeX = endDialog == 1 ? kEvEndDialog : kEvDeselect;
    msg.qualifier = ui.buttonLeftRightSave;
    ui.buttonLeftRightSave = 0;
    return 2;
}

void Button::Draw() const {
    if (!(status & kStDrawn)) return;
    int f = normalFrame;
    const int count = SpriteFrames(*icon, 0);
    if ((status & kStHighlighted) && !(status & kStSelected)) {
        f = highlightedFrame;
    } else if (!(status & (kStDimmed | kStDisabled))) {
        if (status & kStSelected) f = selectedFrame;
    } else {
        f = disabledFrame;
    }
    if (f >= count) f = 0;
    SpriteDrawInterface(*icon, ui.blend, f, 0, 0, static_cast<int>(icon->width), static_cast<int>(icon->height),
                        ui.Screen(), ScreenX(), ScreenY(), false);
}

TextButton::TextButton(Ui& u, int x0, int y0, int w, int h, int id0, const char* image, const char* t,
                       const char* fontName, int normal, int selected, bool end, int hotkey, int style0, int c)
    : Button(u, x0, y0, w, h, id0, image, normal, selected, end, hotkey, style0), textColor(c) {
    text = t ? t : "";
    font = ui.GetFont(fontName);
}

TextButton::~TextButton() { ui.Dispose(font); }

void TextButton::Draw() const {
    if (!(status & kStDrawn)) return;
    Button::Draw();
    int c = textColor;
    if (status & (kStDimmed | kStDisabled)) c += 2;
    const int dy = (status & kStSelected) ? y + parent->y : y + parent->y - 1;
    const int dx = (status & kStSelected) ? x + parent->x + 1 : x + parent->x;
    Bitmap16& screen = ui.Screen();
    res::TextSurface surface{reinterpret_cast<uint8_t*>(screen.Map(0, 0)), screen.Pitch()};
    font->DrawBoundedString(text.c_str(), surface, dx, dy, width, height, c, 5, -1);
}

int FuncButton::Main(Message& msg) {
    const int result = Button::Main(msg);
    if (result != 1 && (status & kStActive) && sleepCount <= 0 && msg.id == kMsgWidget && msg.codeY == id) {
        msg.window = parent;
        return handler(msg);
    }
    return result;
}

// ---- Slider ----

Slider::Slider(Ui& u, int x0, int y0, int w, int h, int id0, int num, Function func, Graphics graphics, int page,
               bool hotKey)
    : Widget(u, x0, y0, w, h, id0, 1), pageSize(page) {
    if (w > h)
        InitGraphics(graphics == kBrown ? "iGPCrDiv.def" : "SlideBuH.def");
    else
        InitGraphics(graphics == kBrown ? "OvButn2.def" : "SlideBuV.def");
    function = func;
    numStates = num;
    hotKeys = hotKey ? 1 : 0;
}

Slider::~Slider() {
    ui.Dispose(bitmap);
    ui.Dispose(sprite);
}

void Slider::InitGraphics(const char* name) {
    if (width > height) {
        length = width;
        sprite = ui.GetSprite(name);
        bitmap = ui.GetBitmap816("slider.pcx");
        knobStart = static_cast<int>(sprite->width);
    } else {
        length = height;
        sprite = ui.GetSprite(name);
        bitmap = ui.GetBitmap816("sliderV.pcx");
        knobStart = static_cast<int>(sprite->height);
    }
    knobPos = knobStart;
    knobRange = length - knobPos * 3;
    oldState = 0;
    currentState = 0;
}

void Slider::SetState(int state) {
    if (state < 0)
        state = 0;
    else if (state >= numStates)
        state = numStates - 1;
    oldState = currentState;
    currentState = state;
    if (numStates <= 1)
        knobPos = knobStart;
    else
        knobPos = knobStart + knobRange * state / (numStates - 1);
}

void Slider::Changed() {
    if (oldState != currentState) {
        oldState = currentState;
        OnValueChanged();
        if (function) function(currentState, parent);
    }
}

void Slider::KeyAccel(int f1, int f2, int f3, int f4, int key) {
    status |= kStSelected;
    Bitmap16& screen = ui.Screen();
    const int sw = static_cast<int>(sprite->width), sh = static_cast<int>(sprite->height);
    SpriteDrawInterface(*sprite, ui.blend, f1, 0, 0, sw, sh, screen, ScreenX(), ScreenY(), false);
    const int endY = parent->y + y - knobStart + length;
    SpriteDrawInterface(*sprite, ui.blend, f2, 0, 0, sw, sh, screen, ScreenX(), endY, false);
    DrawPcx8(bitmap->pcx, f3, 0, width, length - knobStart * 2, screen, ScreenX(), ScreenY() + knobStart, false);
    SpriteDrawInterface(*sprite, ui.blend, f4, 0, 0, sw, sh, screen, ScreenX(), ScreenY() + knobPos, false);
    ui.wm->UpdateScreen(ScreenX(), ScreenY(), width, height);
    ui.timers[kButtonRepeatTimer] = ui.Time() + 60;
    Changed();
    switch (key) {
    case kKeyKp9: SetState(currentState - pageSize); break;
    case kKeyKp3: SetState(currentState + pageSize); break;
    case kKeyKp8:
        --currentState;
        knobPos = knobRange * currentState / (numStates - 1) + knobStart;
        break;
    case kKeyKp2:
        ++currentState;
        knobPos = knobRange * currentState / (numStates - 1) + knobStart;
        break;
    }
    status = static_cast<int16_t>(status & ~kStSelected);
    Draw();
    while (ui.ElapsedSince(ui.timers[kButtonRepeatTimer]) <= 0) {
        ui.host->PollSound();
        ui.host->ProcessWindowsMessage();
    }
    ui.wm->UpdateScreen(ScreenX(), ScreenY(), width, height);
    Changed();
}

int Slider::Main(Message& msg) {
    if (style == kStyleAutoRepeat && (status & kStSelected)) {
        if (ui.ElapsedSince(ui.timers[kButtonRepeatTimer]) > 0) return Deselect(msg);
    }
    if (!(status & kStActive)) {
        if (msg.id != kMsgWidget) return 0;
        return Widget::Main(msg);
    }
    const bool disabled = (status & kStDisabled) != 0;
    switch (msg.id) {
    case kMsgKeyUp:
        if (disabled) return 0;
        if (!(status & kStDrawn) || (status & kStDimmed)) break;
        if (!hotKeys) return 0;
        switch (msg.codeX) {
        case kKeyKp9: KeyAccel(1, 2, 0, 4, kKeyKp9); break;
        case kKeyKp3: KeyAccel(0, 3, 0, 4, kKeyKp3); break;
        case kKeyKp4:
        case kKeyKp8:
            if (currentState > 0) KeyAccel(1, 2, 0, 4, kKeyKp8);
            break;
        case kKeyKp6:
        case kKeyKp2:
            if (currentState < numStates - 1) KeyAccel(0, 3, 0, 4, kKeyKp2);
            break;
        }
        return 0;
    case kMsgLeftDown:
        if (!(status & kStDrawn)) break;
        if (disabled) return 0;
        clickX = static_cast<int16_t>(msg.codeX - parent->x);
        clickY = static_cast<int16_t>(msg.codeY - parent->y);
        if (status & kStDimmed) return 0;
        if (!Hit(clickX, clickY)) return 0;
        Select(msg, false);
        for (;;) {
            if (msg.id == kMsgLeftUp || msg.id == kMsgRightUp) break;
            ui.host->PollSound();
            ui.host->MouseMain(msg);
            if (msg.id == kMsgMouseMove) {
                clickX = static_cast<int16_t>(msg.codeX - parent->x);
                clickY = static_cast<int16_t>(msg.codeY - parent->y);
                if (width > height) {
                    int distance = y - clickY;
                    if (distance < 40 && distance > 0) clickY = y;
                    distance = clickY - y - height;
                    if (distance < 40 && distance > 0) clickY = y;
                    if (clickX >= x + knobStart && clickX < x + width - knobStart && clickY >= y && clickY < y + height)
                        Select(msg, true);
                } else {
                    int distance = x - clickX;
                    if (distance < 40 && distance > 0) clickX = x;
                    distance = clickX - x - width;
                    if (distance < 40 && distance > 0) clickX = x;
                    if (clickX >= x && clickY >= y + knobStart && clickX < x + width && clickY < y + height - knobStart)
                        Select(msg, true);
                }
            }
            ui.host->ProcessWindowsMessage();
            msg = ui.input->GetEvent();
            if (msg.id == kMsgLeftUp) break;
        }
        if (status & kStSelected) {
            Deselect(msg);
            return 2;
        }
        return 1;
    case kMsgLeftUp:
        if (disabled) return 0;
        if (!(status & kStDrawn) || !(status & kStSelected)) break;
        return Deselect(msg);
    case kMsgRightDown:
        if (!(status & kStDrawn)) break;
        clickX = static_cast<int16_t>(msg.codeX - parent->x);
        clickY = static_cast<int16_t>(msg.codeY - parent->y);
        if (!Hit(clickX, clickY)) return 0;
        msg.id = kMsgWidget;
        msg.codeX = kEvRightSelect;
        msg.codeY = id;
        msg.qualifier = kModRight;
        return 2;
    case kMsgWidget:
        switch (msg.codeX) {
        case kCmdSetSliderState:
            if (msg.codeY == id) {
                SetState(msg.extra);
                return 1;
            }
            break;
        case kCmdSetSliderResolution:
            if (msg.codeY == id) {
                SetResolution(msg.extra);
                return 1;
            }
            break;
        }
        break;
    }
    return Widget::Main(msg);
}

int Slider::Select(Message& msg, bool dragging) {
    status |= kStSelected;
    if (width > height) {
        const int click = clickX - x;
        if (click >= knobStart && click < length - knobStart) {
            if (pageSize > 0 && !dragging) {
                if (click < knobPos)
                    SetState(currentState - pageSize);
                else if (click < knobPos + 16)
                    SetKnob(clickX);
                else
                    SetState(currentState + pageSize);
            } else {
                SetKnob(clickX);
            }
        }
    } else {
        const int click = clickY - y;
        if (click >= knobStart && click < length - knobStart) {
            if (pageSize > 0 && !dragging) {
                if (click < knobPos)
                    SetState(currentState - pageSize);
                else if (click >= knobPos + knobStart)
                    SetState(currentState + pageSize);
                else
                    SetKnob(clickY);
            } else {
                SetKnob(clickY);
            }
        }
    }
    Draw();
    ui.wm->UpdateScreen(ScreenX(), ScreenY(), width, height);
    msg.id = kMsgWidget;
    msg.codeX = kEvSelect;
    msg.codeY = id;
    ui.timers[kButtonRepeatTimer] = ui.Time() + 60;
    ui.sliderLeftRightSave = msg.qualifier & kModMask;
    Changed();
    return 2;
}

int Slider::Deselect(Message& msg) {
    if (!(status & kStSelected)) return 0;
    status = static_cast<int16_t>(status & ~kStSelected);
    const int click = width > height ? clickX - x : clickY - y;
    if (click < knobStart && currentState > 0) {
        --currentState;
        knobPos = knobRange * currentState / (numStates - 1) + knobStart;
    } else if (click > length - knobStart && currentState < numStates - 1) {
        ++currentState;
        knobPos = knobRange * currentState / (numStates - 1) + knobStart;
    }
    Draw();
    ui.wm->UpdateScreen(ScreenX(), ScreenY(), width, height);
    msg.id = kMsgWidget;
    msg.codeY = id;
    msg.codeX = kEvDeselect;
    msg.qualifier = ui.sliderLeftRightSave;
    ui.sliderLeftRightSave = 0;
    Changed();
    return 2;
}

void Slider::Draw() const {
    Bitmap16& screen = ui.Screen();
    const int sw = static_cast<int>(sprite->width), sh = static_cast<int>(sprite->height);
    const int sx0 = ScreenX(), sy0 = ScreenY();
    if (width > height) {
        const bool first = (status & kStSelected) && clickX - x < knobStart;
        SpriteDrawInterface(*sprite, ui.blend, first ? 1 : 0, 0, 0, sw, sh, screen, sx0, sy0, false);
        const bool last = (status & kStSelected) && clickX - x > length - knobStart;
        SpriteDrawInterface(*sprite, ui.blend, last ? 3 : 2, 0, 0, sw, sh, screen, sx0 + length - knobStart, sy0, false);
        DrawPcx8(bitmap->pcx, 0, 0, length - knobStart * 2, height, screen, sx0 + knobStart, sy0, false);
        SpriteDrawInterface(*sprite, ui.blend, 4, 0, 0, sw, sh, screen, sx0 + knobPos, sy0, false);
    } else {
        const bool first = (status & kStSelected) && clickY - y < knobStart;
        SpriteDrawInterface(*sprite, ui.blend, first ? 1 : 0, 0, 0, sw, sh, screen, sx0, sy0, false);
        const bool last = (status & kStSelected) && clickY - y > length - knobStart;
        SpriteDrawInterface(*sprite, ui.blend, last ? 3 : 2, 0, 0, sw, sh, screen, sx0, sy0 + length - knobStart, false);
        DrawPcx8(bitmap->pcx, 0, 0, width, length - knobStart * 2, screen, sx0, sy0 + knobStart, false);
        SpriteDrawInterface(*sprite, ui.blend, 4, 0, 0, sw, sh, screen, sx0, sy0 + knobPos, false);
    }
}

void Slider::SetKnob(int in) {
    if (width > height)
        in -= knobStart / 2 + x + knobStart;
    else
        in -= knobStart / 2 + y + knobStart;
    if (in < 0) in = 0;
    if (in > knobRange) in = knobRange;
    const int maximum = numStates - 1;
    currentState = (maximum * in + knobRange / 2) / knobRange;
    if (numStates > 1)
        knobPos = knobStart + currentState * knobRange / maximum;
    else
        knobPos = knobStart;
}

void Slider::UpdateResolution(int num) {
    if (num != numStates) {
        numStates = num > 0 ? num : 1;
        SetState(currentState);
    }
}

void Slider::SetResolution(int num) {
    knobPos = knobStart;
    oldState = 0;
    currentState = 0;
    numStates = num > 0 ? num : 1;
}

void Slider::Enable(bool on) {
    if (on) {
        SendMessage(kCmdClearStatus, kStDisabled);
        SendMessage(kCmdClearStatus, kStyleAutoRepeat);
    } else {
        SendMessage(kCmdSetStatus, kStDisabled);
        SendMessage(kCmdSetStatus, kStyleAutoRepeat);
    }
}

// ---- TextEntry ----

TextEntry::TextEntry(Ui& u, int x0, int y0, int w, int h, int textSize, const char* t, const char* fontName, int c,
                     uint32_t justification, const char* backgroundIcon, int /*backgroundFrame*/, int id0,
                     int /*style*/, int readType, int insetX, int insetY)
    : TextWidget(u, x0, y0, w, h, t, fontName, c, id0, justification, 0, 0x100) {
    if (backgroundIcon) textBack = ui.GetBitmap816(backgroundIcon);
    textLines = 1;
    maxLength = static_cast<uint16_t>(textSize);
    justify = justification;
    if (t) text = t;
    if (readType == kReadInset) {
        attributes = 1;
        boxX = static_cast<int16_t>(x + insetX);
        boxY = static_cast<int16_t>(y + insetY);
        boxWidth = static_cast<int16_t>(width - insetX * 2);
        boxHeight = static_cast<int16_t>(height - insetY * 2);
    } else {
        attributes = 0;
        boxX = x;
        boxY = y;
        boxWidth = width;
        boxHeight = height;
    }
    cursorIndex = static_cast<uint16_t>(text.size());
}

TextEntry::~TextEntry() {
    if (textBack) ui.Dispose(textBack);
}

void TextEntry::SetFocus(bool state) {
    hasFocus = state;
    if (autoDraw) {
        Draw();
        ui.wm->UpdateScreen(ScreenX(), ScreenY(), width, height);
    }
}

char TextEntry::CharPressed(const Message& msg) const {
    char pressed = 0;
    if (msg.codeX >= 0x100) {
        switch ((msg.codeX & 0xff00) >> 8) {
        case kKeyKp0: pressed = '0'; break;
        case kKeyKp1: pressed = '1'; break;
        case kKeyKp2: pressed = '2'; break;
        case kKeyKp3: pressed = '3'; break;
        case kKeyKp4: pressed = '4'; break;
        case kKeyKp5: pressed = '5'; break;
        case kKeyKp6: pressed = '6'; break;
        case kKeyKp7: pressed = '7'; break;
        case kKeyKp8: pressed = '8'; break;
        case kKeyKp9: pressed = '9'; break;
        }
    } else {
        pressed = static_cast<char>(msg.codeX);
        if (pressed == '{' || pressed == '}') pressed = 0;
    }
    return pressed;
}

bool TextEntry::IgnoreKey(const Message& msg) const {
    return msg.codeX == kKeyEscape || msg.codeX == kKeyTab || msg.codeX == kKeyEnter;
}

// textEntryWidget::onKeyPress GOG 0x5bac50.
int TextEntry::OnKeyPress(Message& msg) {
    if (!hasFocus) return 0;
    if (IgnoreKey(msg)) return 0;
    cursorFlashOn = 1;
    const int16_t xLoc = static_cast<int16_t>(x + parent->x);
    const int16_t yLoc = static_cast<int16_t>(y + parent->y);
    std::string core = text;
    if (cursorIndex > core.size()) cursorIndex = static_cast<uint16_t>(core.size());
    switch (msg.codeX) {
    case kKeyKp1: cursorIndex = static_cast<uint16_t>(core.size()); break;
    case kKeyKp7: cursorIndex = 0; break;
    case kKeyKpDecimal:
        if (cursorIndex < core.size()) core.erase(cursorIndex, 1);
        break;
    case kKeyKp4:
        if (cursorIndex > 0) {
            --cursorIndex;
            if (cursorIndex < displayStart) displayStart = static_cast<int16_t>(cursorIndex);
        }
        break;
    case kKeyKp6:
        if (cursorIndex < core.size()) ++cursorIndex;
        break;
    default:
        ui.input->AsciiConvert(msg);
        if (msg.codeX == kKeyAsciiBackspace) {
            if (cursorIndex > 0) {
                core.erase(cursorIndex - 1, 1);
                --cursorIndex;
                if (cursorIndex < displayStart) displayStart = static_cast<int16_t>(cursorIndex);
            }
        } else if (core.size() + 1 < maxLength && msg.codeX) {
            const std::string save = core;
            const char pressed = CharPressed(msg);
            if (pressed) {
                std::string temp = text;
                text = core;
                temp.resize(cursorIndex);
                temp += pressed;
                temp += core.substr(cursorIndex);
                core = temp;
                ++cursorIndex;
                // The line count is taken of the text before the insertion (the original's order).
                if (type != kScrolled && font->LineCount(text.c_str(), boxWidth) > textLines) {
                    core = save;
                    --cursorIndex;
                }
            }
        }
        break;
    }
    SetupDisplayString(core, cursorIndex);
    if (autoDraw) {
        Draw();
        ui.wm->UpdateScreen(xLoc, yLoc, width, height);
    }
    ui.textEntryEscaped = 0;
    msg.id = kMsgWidget;
    msg.codeX = kEvSelect;
    msg.codeY = id;
    return kForward;
}

int TextEntry::Main(Message& msg) {
    if (sleepCount > 0) return 0;
    const bool disabled = (status & kStDisabled) != 0;
    switch (msg.id) {
    case kMsgKeyDown:
        if (disabled) return 0;
        if ((status & kStDrawn) && !(status & kStDimmed)) return OnKeyPress(msg);
        break;
    case kMsgLeftDown:
        if (disabled) return 0;
        [[fallthrough]];
    case kMsgRightDown: {
        if (!(status & kStDrawn)) return 0;
        const int16_t hx = static_cast<int16_t>(msg.codeX - parent->x);
        const int16_t hy = static_cast<int16_t>(msg.codeY - parent->y);
        if (msg.id == kMsgRightDown) {
            if (Hit(hx, hy)) {
                msg.id = kMsgWidget;
                msg.codeX = kEvRightSelect;
                msg.codeY = id;
                msg.qualifier = kModRight;
                return kForward;
            }
        } else if (Hit(hx, hy)) {
            if (!hasFocus && parent) parent->SetFocus(id);
            msg.id = kMsgWidget;
            msg.codeX = kEvSelect;
            msg.codeY = id;
            return kForward;
        }
        return 0;
    }
    case kMsgWidget:
        switch (msg.codeX) {
        case kCmdSetTextLen:
            if (msg.codeY == id) {
                maxLength = static_cast<uint16_t>(msg.extra);
                return kConsume;
            }
            break;
        case kCmdSetText:
            if (msg.codeY == id) {
                SetText(msg.text);
                return kConsume;
            }
            break;
        case kCmdGetText:
            if (msg.codeY == id) {
                msg.text = text.c_str();
                return kConsume;
            }
            break;
        case kCmdSetFocus:
            if (msg.codeY == id) {
                if (!hasFocus) SetFocus(true);
            } else if (hasFocus) {
                SetFocus(false);
            }
            return 0;
        }
        break;
    default:
        if (disabled) return 0;
        break;
    }
    return Widget::Main(msg);
}

void TextEntry::SaveBackground() const {
    if (saveBack) {
        saved = true;
        saveBack->Grab(ui.Screen(), ScreenX(), ScreenY());
    }
}

void TextEntry::Draw() const {
    if (!(status & kStDrawn)) return;
    Bitmap16& screen = ui.Screen();
    if (textBack) {
        DrawPcx8(textBack->pcx, 0, 0, boxWidth, boxHeight, screen, ScreenX(), ScreenY(), false);
    } else if (saveBack) {
        if (!saved)
            SaveBackground();
        else
            saveBack->Draw(0, 0, boxWidth, boxHeight, screen, ScreenX(), ScreenY(), false);
    }
    const int bx = boxX + parent->x, by = boxY + parent->y;
    if (type == kScrolled) {
        std::string shown = text.substr(static_cast<size_t>(displayStart));
        while (font->LineWidth(shown.c_str()) > boxWidth) shown.pop_back();
        DrawText(shown.c_str(), bx, by, boxWidth, boxHeight, color, justify, hasFocus ? cursorIndex : -1);
    } else {
        const int c = (status & kStDimmed) ? kColorPrimaryDim : color;
        DrawText(text.c_str(), bx, by, boxWidth, boxHeight, c, justify, hasFocus ? cursorIndex : -1);
    }
}

void TextEntry::SetupDisplayString(std::string core, uint16_t cursor) {
    if (ui.IsPast(ui.timers[0])) {
        cursorFlashOn = static_cast<uint8_t>(1 - cursorFlashOn);
        ui.timers[0] = ui.Time() + 360;
    }
    if (cursor > 0)
        text = core.substr(0, cursor);
    else
        text.erase();
    if (core.size() > cursor) text.append(core.substr(cursor));
    if (type == kScrolled) {
        for (;;) {
            std::string shown = text.substr(static_cast<size_t>(displayStart));
            if (font->LineWidth(shown.c_str()) <= boxWidth) break;
            shown.resize(static_cast<size_t>(cursor - displayStart + 1));
            if (font->LineWidth(shown.c_str()) <= boxWidth) break;
            ++displayStart;
        }
        if (displayStart > 0) {
            const std::string shown = text.substr(static_cast<size_t>(displayStart - 1));
            if (font->LineWidth(shown.c_str()) <= boxWidth) --displayStart;
        }
    }
}

void TextEntry::SetText(const char* t) {
    TextWidget::SetText(t);
    cursorIndex = static_cast<uint16_t>(text.size());
}

void TextEntry::SetAutoDraw(bool on) {
    autoDraw = on;
    if (on && !textBack && !saveBack) {
        saveBack = std::make_unique<Bitmap16>(boxWidth, boxHeight);
        saved = false;
    }
}

// ---- TextScroller ----

void TextSlider::OnValueChanged() { owner->Refresh(currentState); }

TextScroller::TextScroller(Ui& u, const char* text, int x0, int y0, int w, int h, const char* font, int color,
                           Slider::Graphics graphics)
    : Widget(u, x0, y0, w, h, -1, 1), fontName(font) {
    res::Font* f = ui.GetFont(fontName.c_str());
    int lineY = y;
    lines = f->FillLines(text, width - 24);
    const int visible = height / f->Height();
    if (static_cast<int>(lines.size()) <= visible) {
        lines = f->FillLines(text, width - 3);
        for (int pad = static_cast<int>(lines.size()); pad < visible; ++pad) lines.emplace_back();
    }
    for (int line = 0; line < visible; ++line) {
        lineWidgets.push_back(std::make_unique<TextWidget>(ui, x, lineY, width, f->Height(), lines[line].c_str(),
                                                           fontName.c_str(), color, -1, 0, 0, 8));
        lineY += f->Height();
    }
    const int states = std::max(1, static_cast<int>(lines.size() - lineWidgets.size() + 1));
    slider = std::make_unique<TextSlider>(ui, this, x + width - 16, y, 16, height, -1, states, graphics,
                                          static_cast<int>(lineWidgets.size()), true);
    ui.Dispose(f);
}

TextScroller::~TextScroller() = default;

int TextScroller::Open(int newPriority, Window* p) {
    const int result = Widget::Open(newPriority, p);
    if (result) return result;
    for (size_t i = 0; i < lineWidgets.size(); ++i) p->AddWidget(lineWidgets[i].get(), priority + int(i) + 1);
    p->AddWidget(slider.get(), priority + int(lineWidgets.size()) + 1);
    if (lines.size() <= lineWidgets.size()) {
        slider->SetState(0);
        slider->SetResolution(1);
        slider->SendMessage(kCmdClearStatus, kStActive | kStDrawn);  // hide
    }
    return 0;
}

int TextScroller::Main(Message& msg) {
    if (msg.id == kMsgWidget) {
        switch (msg.codeX) {
        case kCmdDraw:
            if (!background) {
                background = std::make_unique<Bitmap16>(width, height);
                background->Grab(ui.Screen(), ScreenX(), ScreenY());
            }
            break;
        case kCmdSetStatus:
        case kCmdClearStatus:
            for (auto& l : lineWidgets) l->SendMessage(msg.codeX, msg.extra);
            if (lines.size() > lineWidgets.size()) slider->SendMessage(msg.codeX, msg.extra);
            break;
        }
    }
    return Widget::Main(msg);
}

void TextScroller::Refresh(int firstLine) {
    // Before the first draw there is no backdrop: the original dereferences null; nothing is restored here.
    if (background) background->Draw(0, 0, width - 16, height, ui.Screen(), ScreenX(), ScreenY(), false);
    for (size_t i = 0; i < lineWidgets.size(); ++i) {
        lineWidgets[i]->SetText(lines[firstLine + i].c_str());
        lineWidgets[i]->Draw();
    }
    ui.wm->UpdateScreen(ScreenX(), ScreenY(), width, height);
}

void TextScroller::SetText(const char* text) {
    res::Font* f = ui.GetFont(fontName.c_str());
    lines = f->FillLines(text, width - 24);
    if (lines.size() <= lineWidgets.size()) {
        lines = f->FillLines(text, width - 3);
        for (size_t pad = lines.size(); pad < lineWidgets.size(); ++pad) lines.emplace_back();
        slider->SetState(0);
        slider->SetResolution(1);
        slider->SendMessage(kCmdClearStatus, kStActive | kStDrawn);
    } else {
        if (status & kStDrawn) slider->SendMessage(kCmdSetStatus, kStActive | kStDrawn);  // show
        slider->SetResolution(static_cast<int>(lines.size() - lineWidgets.size() + 1));
        slider->SetState(0);
    }
    for (size_t i = 0; i < lineWidgets.size(); ++i) lineWidgets[i]->SetText(lines[i].c_str());
    ui.Dispose(f);
}

}  // namespace h3::ui

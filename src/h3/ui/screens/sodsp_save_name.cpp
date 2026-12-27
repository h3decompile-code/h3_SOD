#include "h3/ui/screens/sodsp_save_name.h"

#include "h3/adv/sodsp_adv_input.h"
#include "h3/content/text.h"
#include "h3/mod/options.h"
#include "h3/ui/sprite.h"
#include "h3/ui/hd_box.h"

namespace h3::ui::screens {

namespace {
constexpr int kWidth = 400, kHeight = 200;
constexpr int kTextX = 0x14, kTextY = 0x16, kTextW = 0x168, kTextH = 0x3c;
constexpr int kFieldX = 0x26, kFieldY = 0x5d, kFieldW = 0x144, kFieldH = 0x22, kFrame = 2;
constexpr int kEditX = 0x27, kEditY = 0x5f, kEditW = 0x140, kEditH = 0x20;
constexpr int kButtonUp = 0x32, kOkX = 0x19, kCancelFromRight = 0x59, kButtonW = 0x40, kButtonH = 0x1e;
constexpr int kEditId = 100, kOk = 0x7805, kCancel = 0x7806, kMiddle = 5;
constexpr int kTextStyle = 8;
constexpr int kEnterCode = 0x1c, kEscapeCode = 1;

// The black field of the text with HD's 4-pixel frame, or a plain line without HD's pictures.
class Field : public Border {
public:
    Field(Ui& u, int x, int y, int w, int h) : Border(u, x, y, w, h, 0, kPictureBorder) {
        if (!mod::Current().hd.commonFiles) return;
        for (int i = 0; i < kPieces; ++i) piece_[i] = u.GetBitmap816(kNames[i]);
    }
    ~Field() override {
        for (res::Pcx8Resource* p : piece_)
            if (p) ui.Dispose(p);
    }
    void Draw() const override {
        Bitmap16& screen = ui.Screen();
        const int x0 = ScreenX(), y0 = ScreenY(), right = x0 + width - kSide, bottom = y0 + height - kSide;
        screen.FillRect(x0, y0, width, height, 0);
        for (const res::Pcx8Resource* p : piece_)
            if (!p) return screen.FrameRect(x0, y0, width, height, kPlainFrame);
        auto put = [&](int i, int x, int y) { DrawPcx8(piece_[i]->pcx, 0, 0, kSide, kSide, screen, x, y, false); };
        for (int x = right; x > x0; x -= kSide) put(kUp, x, y0), put(kDown, x, bottom);
        for (int y = bottom; y > y0; y -= kSide) put(kLeft, x0, y), put(kRight, right, y);
        put(kLeftUp, x0, y0), put(kRightUp, right, y0), put(kLeftDown, x0, bottom), put(kRightDown, right, bottom);
    }

private:
    enum { kLeftUp, kUp, kRightUp, kLeft, kRight, kLeftDown, kDown, kRightDown, kPieces };
    static constexpr const char* kNames[kPieces] = {"hd_fr_lu.pcx", "hd_fr_u.pcx",  "hd_fr_ru.pcx", "hd_fr_l.pcx",
                                                    "hd_fr_r.pcx",  "hd_fr_ld.pcx", "hd_fr_d.pcx",  "hd_fr_rd.pcx"};
    static constexpr int kSide = 4;
    static constexpr uint16_t kPlainFrame = 0xc5a8;  // a dull gold
    res::Pcx8Resource* piece_[kPieces] = {};
};

}  // namespace

SodSpSaveNameWindow::SodSpSaveNameWindow(ScreenWorld& w, const std::string& prefix)
    : AdvPopup(w, (kScreenWidth - kWidth) / 2, (kScreenHeight - kHeight) / 2, kWidth, kHeight,
               kWinSaveBackground | kWinShadowed) {
    Own(std::make_unique<HdBox>(ui, 0, 0, width, height, 0, world.localPlayer, false));
    Own(std::make_unique<TextWidget>(ui, kTextX, kTextY, kTextW, kTextH, content::CoreGameText("sodsp.quicksave.ask").c_str(),
                                     "medfont.fnt", 1, 0, kMiddle, 0, kTextStyle));
    Own(std::make_unique<Field>(ui, kFieldX - kFrame, kFieldY - kFrame, kFieldW + kFrame, kFieldH + 2 * kFrame));
    edit_ = Own(std::make_unique<TextEntry>(ui, kEditX, kEditY, kEditW, kEditH, int(adv::SodSpQuickSaves::kMaxPrefix) + 1,
                                            prefix.c_str(), "medfont.fnt", 1, kMiddle, nullptr, 0, kEditId, 0, 0, 0, 0));
    auto button = [&](int at, int id, const char* def, int key) {
        BitmapBorder* b = Own(std::make_unique<BitmapBorder>(ui, at - 1, height - kButtonUp - 1, 0, 0, 0, "Box64x30.pcx", kPictureBorder));
        if (b->image) b->width = int16_t(b->image->pcx.width), b->height = uint16_t(b->image->pcx.height);
        Own(std::make_unique<Button>(ui, at, height - kButtonUp, kButtonW, kButtonH, id, def, 0, 1, true, key, kButtonStyle));
    };
    button(kOkX, kOk, "iOkay.def", kEnterCode);
    button(width - kCancelFromRight, kCancel, "iCancel.def", kEscapeCode);
    for (Widget* wd : widgets) AddWidget(wd, -1);
    edit_->SetAutoDraw(false);
    SetFocus(kEditId);
}

int SodSpSaveNameWindow::WindowHandler(Message& msg) {
    const int result = AdvPopup::WindowHandler(msg);
    // 0x10008c20 sets the text anew at every message, without the characters a file name cannot have: the cursor always
    // goes to the end, after the arrows and a click in the text too.
    const bool typed = msg.id == kMsgWidget && msg.codeX == kEvSelect && msg.codeY == kEditId;
    std::string clean = edit_->text;
    const bool stripped = adv::SodSpQuickSaves::Strip(clean), moved = edit_->cursorIndex != clean.size();
    if (stripped || moved) edit_->SetText(clean.c_str());
    if (typed || stripped || moved) DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
    return result ? result : kConsume;
}

bool SodSpSaveNameWindow::Run(std::string& prefix, int pointerFrame, int pointerSet) {
    world.host->SetPointer(0, 0);
    DoModal(false);
    world.host->SetPointer(pointerFrame, pointerSet);
    if (ui.wm->dialogReturn != kOk) return false;  // the buttons close the window themselves
    prefix = edit_->text;
    return true;
}

}  // namespace h3::ui::screens

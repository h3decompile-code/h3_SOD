// The letters of the main menu's own entries and of the system options' plates (h3/ui/layer.h), drawn by Windows: the menus of the original and of
// its translations are lettered in Times New Roman Bold.
#include <algorithm>
#include <climits>
#include <cstdint>
#include <string>
#include <vector>

#include "app/app.h"
#include "app/win.h"
#include "h3/ui/layer.h"

namespace app {

bool App::Letters(const std::string& text, int size, int spacing, h3::ui::LetterMask& out) {
    constexpr int kFiner = 8;           // drawn so many times larger, then averaged
    constexpr int kSide = 4, kBelow = 8;  // empty columns at the sides, rows under the baseline
    constexpr int kAbove = 2;
    const int length = MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), nullptr, 0);
    if (length <= 0) return false;
    std::wstring wide(size_t(length), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), wide.data(), length);
    HDC dc = CreateCompatibleDC(nullptr);
    if (!dc) return false;
    HFONT font = CreateFontW(-size * kFiner, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_TT_PRECIS,
                             CLIP_DEFAULT_PRECIS, NONANTIALIASED_QUALITY, VARIABLE_PITCH | FF_ROMAN, L"Times New Roman");
    const HGDIOBJ oldFont = SelectObject(dc, font);
    SetTextCharacterExtra(dc, spacing * kFiner);
    SIZE extent{};
    GetTextExtentPoint32W(dc, wide.c_str(), length, &extent);
    out.w = (int(extent.cx) + kFiner - 1) / kFiner - spacing + kSide * 2;
    out.h = size + kAbove + kBelow;
    out.baseline = size + kAbove;
    constexpr int kFull = 255;
    const int w = out.w * kFiner, h = out.h * kFiner;
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof info.bmiHeader;
    info.bmiHeader.biWidth = w;
    info.bmiHeader.biHeight = -h;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = sizeof(uint32_t) * CHAR_BIT;
    void* bits = nullptr;
    HBITMAP bitmap = extent.cx > 0 ? CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0) : nullptr;
    if (bitmap) {
        const HGDIOBJ oldBitmap = SelectObject(dc, bitmap);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(kFull, kFull, kFull));
        SetTextAlign(dc, TA_BASELINE | TA_LEFT);
        TextOutW(dc, kSide * kFiner, out.baseline * kFiner, wide.c_str(), length);
        GdiFlush();
        const uint32_t* row = static_cast<const uint32_t*>(bits);
        std::vector<int> sum(size_t(out.w) * size_t(out.h));
        for (int y = 0; y < h; ++y, row += w)
            for (int x = 0; x < w; ++x)
                if (row[x] & kFull) ++sum[size_t(y / kFiner) * size_t(out.w) + size_t(x / kFiner)];
        out.cover.resize(sum.size());
        for (size_t i = 0; i < sum.size(); ++i) out.cover[i] = uint8_t(sum[i] * kFull / (kFiner * kFiner));
        SelectObject(dc, oldBitmap);
        DeleteObject(bitmap);
    }
    SelectObject(dc, oldFont);
    DeleteObject(font);
    DeleteDC(dc);
    return bitmap != nullptr;
}

}  // namespace app

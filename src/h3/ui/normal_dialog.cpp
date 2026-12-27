#include "h3/ui/normal_dialog.h"

#include <algorithm>
#include <cstdarg>
#include <cstdio>

#include "h3/game/artifacts.h"
#include "h3/game/heroes.h"
#include "h3/game/spells.h"
#include "h3/mod/number_text.h"
#include "h3/mod/options.h"
#include "h3/ui/hd_spell_scroll.h"

namespace h3::ui {

namespace {

constexpr int kIconMaxTextWidth = 110;
constexpr int kIconMaxRows = 2;
constexpr int kDialogIconCount = 8;  // NormalDialogInfo::icons

// formatString 0x50c600: sprintf into a string.
std::string Format(const char* fmt, ...) {
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    return buf;
}

// A resource count: "%d", empty for 0, "%d" of the count past -100000, otherwise the per-day text.
std::string CountText(int qualifier, DialogTextSource* texts) {
    if (qualifier > 0) return Format("%d", qualifier);
    if (qualifier == 0) return "";
    if (qualifier < -100000) return Format("%d", qualifier + 100000);
    return Format(texts->PerDayFormat().c_str(), -qualifier);
}

// The name tables type_dialog_icon::set reads without a check (GOG): akArtifactTraits [[0x660b68] + (ushort)q * 0x20]
// (144 rows in .bss, filled from artraits.txt), akSpellTraits [[0x687f58] + q * 0x88 + 0x10] (81 rows), g_colors
// 0x6a7df8[q] (8 pointers in .bss), g_secondarySkillLevels 0x6a7570[q % 3] (q % 3 < 0 for a negative q not a multiple
// of 3: the .bss globals before it) and akSSkillTraits [[0x67dcf0] + (q / 3 - 1) * 0x10] (28 rows in .bss). Past them
// the image holds other runtime globals: refused. getArmyName checks 0 <= type <= 150 (g_creatureTypeLast) and gives ""
// outside; type 150 itself reads row 150 of the 150-row traits (name pointers 8 / 10 at 0x6747c4 / 0x6747c8): refused.
constexpr int kColorNames = 8;
constexpr int kCreatureTypeLast = 150;

// g_townBuildingSpriteNames 0x67f578.
const char* const kBuildingSprites[9] = {"HALLCSTL.def", "HALLRAMP.def", "HALLtowr.def", "HALLINFR.def", "HALLNECR.def",
                                         "HALLDUNG.def", "HALLSTRN.def", "HALLFORT.def", "HALLelem.def"};

}  // namespace

void DialogIcon::Set(Ui& ui, int res, int q, const res::Font& smallFont, DialogTextSource* texts) {
    resource = res;
    qualifier = q;
    textWidth = textHeight = spriteWidth = spriteHeight = 0;
    frame = 0;
    captionUndefined = false;
    if (resource == kResNone) return;
    // The name reads past their tables (see kColorNames): refused before anything is measured.
    const auto undefined = [&] {
        captionUndefined = true;
        text.clear();
    };
    switch (resource) {
    case kResBuilding0: case kResBuilding0 + 1: case kResBuilding0 + 2: case kResBuilding0 + 3:
    case kResBuilding0 + 4: case kResBuilding0 + 5: case kResBuilding0 + 6: case kResBuilding0 + 7:
    case kResBuilding8:
        spriteName = kBuildingSprites[resource - kResBuilding0];
        text = texts->BuildingName(resource - kResBuilding0, qualifier);
        frame = qualifier;
        break;
    case kResWood: case kResWood + 1: case kResWood + 2: case kResWood + 3: case kResWood + 4: case kResWood + 5:
    case kResGold:
        text = CountText(qualifier, texts);
        // SoD_SP's ResourcesFormat (LoHook 0x4f55f8, handler 0x1000a7d0): commas. Not on the small gold icon.
        if (qualifier > mod::kSodSpPlainNumber && mod::SodSpNumbers()) {
            text = mod::SodSpCommas(qualifier);
            mod::NoteChange("resourcesFormat");
        }
        spriteName = "resour82.def";
        frame = resource;
        break;
    case kResSmallGold:
        text = CountText(qualifier, texts);
        spriteName = "resource.def";
        frame = kResGold;
        break;
    case kResArtifact:
        if (static_cast<uint16_t>(qualifier) >= game::kArtifactCount) return undefined();
        text = texts->ArtifactName(static_cast<uint16_t>(qualifier));
        spriteName = "artifact.def";
        frame = static_cast<uint16_t>(qualifier);
        break;
    case kResSpell:
        if (qualifier < 0 || qualifier >= game::kSpellCount) return undefined();
        text = texts->SpellName(qualifier);
        spriteName = "spellScr.def";
        frame = qualifier;
        break;
    case kResColor:
        if (qualifier < 0 || qualifier >= kColorNames) return undefined();
        text = texts->ColorName(qualifier);
        spriteName = "crest58.def";
        frame = qualifier;
        break;
    case kResAttack: case kResAttack + 1: case kResAttack + 2: case kResKnowledge:
        spriteName = "pskill.def";
        frame = resource - kResAttack;
        if (qualifier == 0)
            text = "";
        else if ((static_cast<uint32_t>(qualifier) >> 16) == 1)
            text = Format("%d %s", static_cast<uint16_t>(qualifier), texts->StatName(frame).c_str());
        else
            text = Format("+%d %s", qualifier, texts->StatName(frame).c_str());
        break;
    case kResMonster: {
        const uint32_t count = static_cast<uint32_t>(qualifier) >> 16;
        const int creature = static_cast<uint16_t>(qualifier);
        if (creature == kCreatureTypeLast) return undefined();  // past it getArmyName gives ""
        frame = creature + 2;
        if (count != 0)
            text = Format("%d %s", count, texts->ArmyName(creature, int(count)).c_str());
        else
            text = texts->ArmyName(creature, 2);
        spriteName = "twcrport.def";
        break;
    }
    case kResSecondarySkill: {
        // The qualifier is (skill + 1) * 3 + level: three levels (basic, advanced, expert) per skill.
        constexpr int kSkillLevels = 3;
        const int level = qualifier % kSkillLevels, skill = qualifier / kSkillLevels - 1;
        if (level < 0 || skill < 0 || skill >= game::kSecondarySkillCount) return undefined();
        text = texts->SkillLevel(level);
        text += " ";
        text += texts->SkillName(skill);
        spriteName = "secsk82.def";
        frame = qualifier;
        break;
    }
    case kResExperience:
        spriteName = "pskill.def";
        frame = 4;
        if (qualifier == -1)
            text = texts->OneLevelBonus();
        else if (qualifier == 0)
            text = "";
        else
            text = Format("%d", qualifier);
        break;
    case kResMana:
        spriteName = "pskill.def";
        frame = 5;
        text = Format("%d %s", qualifier, texts->SpellPointsLabel().c_str());
        break;
    case kResGoodMorale: spriteName = "imrl82.def"; frame = 4; break;
    case kResNeutralMorale: spriteName = "imrl82.def"; frame = 3; break;
    case kResBadMorale: spriteName = "imrl82.def"; frame = 2; break;
    case kResGoodLuck: spriteName = "ilck82.def"; frame = 4; break;
    case kResNeutralLuck: spriteName = "ilck82.def"; frame = 3; break;
    case kResBadLuck: spriteName = "ilck82.def"; frame = 2; break;
    default:
        spriteName = "resour82.def";
        frame = resource;
        break;
    }
    res::Def* image = ui.GetSprite(spriteName.c_str());
    spriteWidth = static_cast<int>(image->width) + 2;
    spriteHeight = static_cast<int>(image->height) + 2;
    ui.Dispose(image);
    // HD.UI.Ext.SpellScroll's HiHook 0x4f5540 (HD_SOD 0x0103ab80): a scroll with a spell in the high word shows it (the
    // measures stay artifact.def's: HD writes the name after the original).
    if (mod::Current().hd.spellScroll && resource == kResArtifact && static_cast<uint16_t>(qualifier) == kHdSpellScroll) {
        spriteName = kHdSpellScrollArt;
        frame = int(static_cast<uint32_t>(qualifier) >> 16);
        mod::NoteChange("spellScroll");
    }
    if (text.empty()) return;

    textWidth = std::max(spriteWidth, 50);
    const char* current = text.c_str();
    while (*current) {
        while (*current == ' ') ++current;
        int wordWidth = 2;
        while (*current && *current != ' ') {
            wordWidth += smallFont.CharacterWidth(static_cast<uint8_t>(*current));
            ++current;
        }
        if (wordWidth > textWidth) textWidth = wordWidth;
    }
    textWidth = std::min(textWidth, kIconMaxTextWidth);
    int lines = smallFont.LineCount(text.c_str(), textWidth);
    textHeight = smallFont.Height() * lines;
    while (lines > 1 && textHeight > textWidth * 2 / 3) {
        textWidth = textWidth * 3 / 2;
        textWidth = std::min(textWidth, kIconMaxTextWidth);
        lines = smallFont.LineCount(text.c_str(), textWidth);
        textHeight = smallFont.Height() * lines;
        if (textWidth == kIconMaxTextWidth) break;
    }
}

namespace {
// The tallest text of a box before it gets a scroll bar: the original's.
constexpr int kTextLimit = 200, kHdTextLimitNoRewards = 0x1c8;
// HD's own (HD_SOD 0x011145d0): extendedDialog's hook 0x0103bd90 sets it by whether that box has rewards, and it stays for
// every message box after it.
int g_hdTextLimit = kTextLimit;
}  // namespace

NormalDialogInfo MakeNormalDialogInfo(Ui& ui, const char* text, int type, int x, int y, int res1, int extra1, int res2,
                                      int extra2, int special, int timeout, int res3, int extra3,
                                      const res::Font& smallFont, DialogTextSource* texts) {
    NormalDialogInfo info;
    info.text = text;
    info.x = x;
    info.y = y;
    info.width = 256;
    info.height = 128;
    info.textX = 20;
    info.textY = 30;
    info.type = type;
    info.special = special;
    info.timeout = timeout;
    info.icons[0].Set(ui, res1, extra1, smallFont, texts);
    info.icons[1].Set(ui, res2, extra2, smallFont, texts);
    info.icons[2].Set(ui, res3, extra3, smallFont, texts);
    for (int i = 3; i < kDialogIconCount; ++i) info.icons[i].Set(ui, kResNone, -1, smallFont, texts);
    return info;
}

NormalDialogInfo ExtendedDialogPage(Ui& ui, const std::string& text, const std::vector<std::pair<int32_t, int32_t>>& rewards,
                                    size_t& i, int x, int y, int timeout, const res::Font& smallFont,
                                    const res::Font& mediumFont, DialogTextSource* texts) {
    g_hdTextLimit = rewards.empty() ? kHdTextLimitNoRewards : kTextLimit;
    const size_t count = std::min<size_t>(rewards.size() - i, 8);
    NormalDialogInfo info;
    info.text = text;
    info.timeout = timeout;
    info.x = x;
    info.y = y;
    info.width = 256;
    info.height = 128;
    info.textX = 25;
    info.textY = 30;
    info.type = kMbOk;  // NORMAL_DIALOG_DEFAULT
    info.special = -1;
    size_t icon = 0;
    for (; icon < count; ++icon, ++i) info.icons[icon].Set(ui, rewards[i].first, rewards[i].second, smallFont, texts);
    for (; icon < kDialogIconCount; ++icon) info.icons[icon].Set(ui, kResNone, -1, smallFont, texts);
    CalculateNormalDialogSize(info, mediumFont);
    return info;
}

void CalculateNormalDialogSize(NormalDialogInfo& info, const res::Font& font) {
    if (&RulesLayout() != &Layout()) {
        const auto there = std::make_shared<NormalDialogInfo>(info);
        CalculateNormalDialogSize(*there, font, RulesLayout());
        info.played = there;
    }
    CalculateNormalDialogSize(info, font, Layout());
}

void CalculateNormalDialogSize(NormalDialogInfo& info, const res::Font& font, const ScreenLayout& screen) {
    // The icon walk indexes the two-row height arrays with i / iconsPerLine, which passes row 1 when the icons do not
    // start in slot 0 (one icon in slot 2: row 2). The original's frame is modelled to keep what such writes hit:
    // f[k] is the dword at ebp-0x2c+4k - iconHeight[0..1], labelHeight[0..1], two scratch slots around iconsPerLine
    // and i, iconRows, numIcons, spacing - and each value is read from it where the code reads memory.
    enum { kIcon0 = 0, kLabel0 = 2, kScratchA = 4, kPerLine = 5, kIndex = 6, kScratchB = 7, kRows = 8, kCount = 9,
           kSpacing = 10, kFrame = 11 };
    int32_t f[kFrame] = {};
    int widestIcon = 0;
    f[kSpacing] = 0;
    int count = 0;
    for (const DialogIcon& icon : info.icons)
        if (icon.resource != kResNone) ++count;
    f[kCount] = count;
    f[kRows] = (count + 3) / 4;
    if (f[kRows] > 0) f[kPerLine] = (count + f[kRows] - 1) / f[kRows];
    int i = 0;
    for (int slot = 0; slot < 8; ++slot) {  // the record pointer walks the slots; the counter is i
        const DialogIcon& icon = info.icons[slot];
        if (icon.resource != kResNone) {
            if (f[kPerLine] == 0) {  // a division by zero in the original
                info.layoutUndefined = true;
                return;
            }
            const int row = i / f[kPerLine];
            if (row < 0 || row > kRows - kLabel0) {  // past the modelled frame
                info.layoutUndefined = true;
                return;
            }
            f[kScratchB] = widestIcon;
            f[kScratchA] = icon.spriteWidth;
            widestIcon = icon.spriteWidth < widestIcon ? f[kScratchB] : f[kScratchA];
            f[kScratchA] = widestIcon;
            f[kScratchB] = icon.textWidth;
            widestIcon = icon.textWidth < widestIcon ? f[kScratchA] : f[kScratchB];
            const int diff = icon.textWidth - icon.spriteWidth;
            const int spacingWas = f[kSpacing];
            f[kScratchA] = diff;
            f[kScratchB] = spacingWas;
            const int spacing = spacingWas < diff ? f[kScratchA] : f[kScratchB];
            const int oldIcon = f[kIcon0 + row];
            f[kSpacing] = spacing;
            f[kScratchA] = icon.spriteHeight;
            f[kScratchB] = oldIcon;
            f[kIcon0 + row] = oldIcon < icon.spriteHeight ? f[kScratchA] : f[kScratchB];
            const int oldLabel = f[kLabel0 + row];
            f[kScratchA] = icon.textHeight;
            f[kScratchB] = oldLabel;
            f[kLabel0 + row] = oldLabel < icon.textHeight ? f[kScratchA] : f[kScratchB];
            i = f[kIndex];
        }
        ++i;
        f[kIndex] = i;
        if (i >= 8) break;
    }
    const int numIcons = f[kCount];
    const int iconRows = f[kRows];
    const int spacing = f[kSpacing];
    if (iconRows > kIconMaxRows) {  // the later loops would read the frame's other slots
        info.layoutUndefined = true;
        return;
    }
    const int labelHeight[kIconMaxRows] = {f[kLabel0], f[kLabel0 + 1]};
    const int iconHeight[kIconMaxRows] = {f[kIcon0], f[kIcon0 + 1]};
    info.width = 40;
    if (numIcons > 0) {
        const int perRow = (numIcons + iconRows - 1) / iconRows;
        info.width = std::max(info.width, (perRow - 1) * (spacing + 40) + perRow * widestIcon + 40);
    }
    info.textExpansion = false;
    info.textWidth = std::max(256, font.LongestWordLength(info.text.c_str()));
    const int maximumWidth = font.LongestLineWidth(info.text.c_str());
    bool widthChanged;
    do {
        widthChanged = false;
        const int lines = font.LineCount(info.text.c_str(), info.textWidth);
        info.textHeight = font.Height() * lines;
        if (maximumWidth <= info.textWidth) {
            info.textWidth = maximumWidth;
            break;
        }
        if (info.textWidth < 578 && (info.textHeight > 200 || 3 * info.textHeight > 2 * info.textWidth)) {
            info.textWidth = std::min(3 * info.textWidth / 2, 578);
            widthChanged = true;
        } else {
            info.textWidth = font.LongestWrappedLineWidth(info.text.c_str(), info.textWidth);
        }
    } while (widthChanged);
    // HD's tallest text before a scroll bar (HD_SOD 0x0103bd90, 0x0103bdf0): its variable and half of the screen's growth.
    const int textLimit = screen.Plain() ? kTextLimit : g_hdTextLimit + screen.dy / 2;
    if (info.textHeight > textLimit) {
        info.textHeight = textLimit;
        info.textExpansion = true;
    }
    info.width = std::max(info.width, info.textWidth + 50);
    info.width = (info.width + 63) & ~63;
    if (info.type == kMbPopup && info.width < 128)
        info.width = 128;
    else if (info.type != kMbPopup && info.width < 256)
        info.width = 256;
    info.textWidth = info.width - 50;
    if (mod::SodSpLoaded()) info.textX = (info.width - info.textWidth) >> 1;  // SoD_SP's HiHook 0x4f6410: in the middle

    int boxHeight = 60 + info.textHeight;
    if (numIcons > 0) {
        boxHeight += 20;
        for (int r = 0; r < iconRows; ++r) boxHeight += labelHeight[r] + iconHeight[r];
        boxHeight += 20 * (iconRows - 1);
    }
    if (info.type != kMbPopup) boxHeight += 50;
    info.height = (boxHeight + 63) & ~63;
    info.height = std::max(info.height, 128);
    info.textY += (info.height - boxHeight) / 2;
    // The caller's place is one on the whole surface: HD writes its screen's size over the 800 and 600 of these tests
    // (ENG 0x4f6713, 0x4f671d, 0x4f6736, 0x4f673d) and moves no caller's place by the window's corner.
    const bool centredX = info.x == -1 || info.x + info.width >= screen.w - 1;
    const bool centredY = info.y == -1 || info.y + info.height >= screen.h - 1;
    if (centredX) info.x = (screen.w - info.width) / 2;
    if (centredY) info.y = (screen.h - info.height) / 2;
    if (!screen.Original()) {
        info.wholeScreen = !centredX || !centredY || info.height > kScreenHeight || info.width > kScreenWidth;
        if (!info.wholeScreen) info.x -= screen.centerX, info.y -= screen.centerY;
    }
    if (numIcons == 0) return;

    int iconY = info.height - labelHeight[0] - 30;
    if (info.type != kMbPopup) iconY -= 50;
    if (iconRows == kIconMaxRows) iconY -= labelHeight[1] + iconHeight[1] + 20;
    int first = 0;
    DialogIcon* ic = info.icons;
    for (int r = 0; r < iconRows; ++r) {
        const int rowsLeft = iconRows - r;
        const int inRow = (numIcons - first + rowsLeft - 1) / rowsLeft;
        switch (inRow) {
        case 1:
            ic[first].spriteX = (info.width - ic[first].spriteWidth) / 2;
            break;
        case 2:
            ic[first].spriteX = (info.width - spacing - 40) / 2 - ic[first].spriteWidth;
            ic[first + 1].spriteX = (info.width + spacing + 40) / 2;
            break;
        case 3:
            ic[first + 1].spriteX = (info.width - ic[first + 1].spriteWidth) / 2;
            ic[first].spriteX = ic[first + 1].spriteX - ic[first].spriteWidth - 40;
            ic[first + 2].spriteX = ic[first + 1].spriteX + ic[first + 1].spriteWidth + 40;
            break;
        case 4:
            ic[first + 1].spriteX = (info.width - spacing - 40) / 2 - ic[first + 1].spriteWidth;
            ic[first].spriteX = ic[first + 1].spriteX - ic[first].spriteWidth - 40;
            ic[first + 2].spriteX = (info.width + spacing + 40) / 2;
            ic[first + 3].spriteX = ic[first + 2].spriteX + ic[first + 2].spriteWidth + 40;
            break;
        }
        for (int k = 0; k < inRow; ++k) {
            ic[first].textY = iconY;
            ic[first].spriteY = iconY - ic[first].spriteHeight;
            ic[first].textX = ic[first].spriteX + (ic[first].spriteWidth - ic[first].textWidth) / 2;
            ++first;
        }
        // The second row's heights for every row (the original's).
        iconY += labelHeight[1] + iconHeight[1] + 20;
    }
}

void QuickviewSize(Ui& ui, const char* text, const res::Font& mediumFont, int& width, int& height) {
    NormalDialogInfo info;
    info.text = text;
    info.type = kMbPopup;
    info.x = -1;
    info.y = -1;
    for (DialogIcon& icon : info.icons) icon.Set(ui, kResNone, 0, mediumFont, nullptr);
    CalculateNormalDialogSize(info, mediumFont);
    width = info.width;
    height = info.height;
}

std::vector<DialogWidgetSpec> NormalDialogWidgets(const NormalDialogInfo& info, const res::Font& mediumFont,
                                                  const char* levelUpOr) {
    std::vector<DialogWidgetSpec> out;
    DialogWidgetSpec text;
    text.kind = info.textExpansion ? DialogWidgetSpec::kScroller : DialogWidgetSpec::kText;
    text.x = info.textX;
    text.y = info.textY;
    text.w = info.textWidth;
    text.h = info.textHeight;
    text.id = info.textExpansion ? -1 : 1;
    text.text = info.text;
    text.font = "medfont.fnt";
    out.push_back(text);

    int left = info.width / 2 - 74;
    if (left < 1) left = 1;
    int right = info.width / 2 + 8;
    if (right > info.width - 66) right = info.width - 66;
    const int center = (info.width - 66) / 2;
    const int buttonY = info.height - 62;
    auto button = [&](int x, int borderId, int id, const char* def, int hotkey, bool enabled) {
        DialogWidgetSpec b;
        b.kind = DialogWidgetSpec::kPicture;
        b.x = x;
        b.y = buttonY;
        b.w = 66;
        b.h = 32;
        b.id = borderId;
        b.image = "Box64x30.pcx";
        out.push_back(b);
        DialogWidgetSpec k;
        k.kind = DialogWidgetSpec::kButton;
        k.x = x + 1;
        k.y = buttonY + 1;
        k.w = 64;
        k.h = 30;
        k.id = id;
        k.image = def;
        k.hotkey = hotkey;
        k.enabled = enabled;
        out.push_back(k);
    };
    switch (info.type) {
    case kMbYesNo:
        button(left, 0x7869, kReturnAccept, "iOkay.def", 0x1c, true);
        button(right, 0x786a, kReturnDecline, "iCancel.def", 1, true);
        break;
    case kMbOkCancel:
    case kMbChooseOptional:
        button(right, 0x7865, kReturnCancel, "iCancel.def", 1, true);
        button(left, 0x7866, kReturnOk, "iOkay.def", 0x1c, info.type != kMbChooseOptional);
        break;
    case kMbOk:
    case kMbWait:
        button(center, 0x7866, kReturnOk, "iOkay.def", 0x1c, true);
        break;
    case kMbChoose:
        button(center, 0x7866, kReturnOk, "iOkay.def", 0x1c, false);
        break;
    case kMbCancel:
        button(center, 0x7865, kReturnCancel, "iCancel.def", 1, true);
        break;
    default: break;
    }
    for (int i = 0; i < kDialogIconCount && info.icons[i].resource != kResNone; ++i) {
        const DialogIcon& icon = info.icons[i];
        DialogWidgetSpec im;
        im.kind = DialogWidgetSpec::kIcon;
        im.x = icon.spriteX;
        im.y = icon.spriteY;
        im.w = icon.spriteWidth;
        im.h = icon.spriteHeight;
        im.id = -1;
        im.image = icon.spriteName;
        im.frame = icon.frame;
        out.push_back(im);
        if (!icon.text.empty()) {
            DialogWidgetSpec t;
            t.kind = DialogWidgetSpec::kText;
            t.x = icon.textX;
            t.y = icon.textY;
            t.w = icon.textWidth;
            t.h = icon.textHeight;
            t.id = -1;
            t.text = icon.text;
            t.font = "smalfont.fnt";
            out.push_back(t);
        }
        DialogWidgetSpec f;
        f.kind = DialogWidgetSpec::kFrame;
        f.x = icon.spriteX - 1;
        f.y = icon.spriteY - 1;
        f.w = icon.spriteWidth + 2;
        f.h = icon.spriteHeight + 2;
        f.id = 0x7809 + i;
        f.visible = false;
        f.resource = icon.resource;
        f.qualifier = icon.qualifier;
        out.push_back(f);
    }
    if (info.special == 1) {
        DialogWidgetSpec s;
        s.kind = DialogWidgetSpec::kText;
        s.w = mediumFont.LineWidth(levelUpOr);
        s.h = mediumFont.Height();
        s.x = (info.width - s.w) / 2;
        s.y = info.icons[0].textY - s.h;
        s.id = -1;
        s.text = levelUpOr;
        s.font = "medfont.fnt";
        out.push_back(s);
    }
    return out;
}

NormalDialogFrame::NormalDialogFrame(Ui& u, int x0, int y0, int w, int h, int id0, int res, int q)
    : ColoredBorderFrame(u, x0, y0, w, h, id0, (*u.systemPalette)[45], 0x400), resource(res), qualifier(q) {}

// type_normal_dialog_frame::handleClick GOG 0x4f0b20: a right press on the icon shows its popup
// (screens::ResourceHelpDialog through the host) and is consumed; anything else is not.
bool NormalDialogFrame::HandleClick(bool down, bool right) {
    if (down && right) {
        ui.host->ResourceHelp(resource, qualifier);
        return true;
    }
    return false;
}

std::unique_ptr<DialogBox> BuildNormalDialog(Ui& ui, const NormalDialogInfo& info,
                                             const std::vector<DialogWidgetSpec>& specs, int localPlayer) {
    auto box = std::make_unique<DialogBox>(ui, info.x, info.y, info.width, info.height, 0x12);
    box->fullScreen = info.wholeScreen;
    if (const NormalDialogInfo* p = info.played.get())
        box->played = {p->x, p->y, p->height, p->textY + p->textHeight};
    // The original always has a game, so its local player (a pointer into the player array) is never null.
    for (int id = box->beginId; id <= box->endId; ++id)
        box->BroadcastMessage(kMsgWidget, kCmdSetPlayerColors, id, localPlayer);
    std::vector<Widget*> made;
    for (const DialogWidgetSpec& s : specs) {
        std::unique_ptr<Widget> w;
        switch (s.kind) {
        case DialogWidgetSpec::kScroller:
            w = std::make_unique<TextScroller>(ui, s.text.c_str(), s.x, s.y, s.w, s.h, s.font.c_str(), kColorPrimary,
                                               Slider::kBrown);
            break;
        case DialogWidgetSpec::kText:
            w = std::make_unique<TextWidget>(ui, s.x, s.y, s.w, s.h, s.text.c_str(), s.font.c_str(), kColorPrimary, s.id,
                                             1, 0, 8);
            break;
        case DialogWidgetSpec::kPicture:
            w = std::make_unique<BitmapBorder>(ui, s.x, s.y, s.w, s.h, s.id, s.image.c_str(), 0x800);
            break;
        case DialogWidgetSpec::kButton:
            w = std::make_unique<Button>(ui, s.x, s.y, s.w, s.h, s.id, s.image.c_str(), 0, 1, false, s.hotkey, 2);
            if (!s.enabled) w->Enable(false);
            break;
        case DialogWidgetSpec::kIcon:
            w = std::make_unique<IconWidget>(ui, s.x, s.y, s.w, s.h, s.id, s.image.c_str(), s.frame, 0, false, 0,
                                             IconWidget::kPlain);
            break;
        case DialogWidgetSpec::kFrame:
            w = std::make_unique<NormalDialogFrame>(ui, s.x, s.y, s.w, s.h, s.id, s.resource, s.qualifier);
            if (!s.visible) w->SendMessage(kCmdClearStatus, kStDrawn);
            break;
        }
        if (w) made.push_back(box->Keep(std::move(w)));
    }
    for (Widget* w : made) box->AddWidget(w, -1);
    return box;
}

// doNormalDialog GOG 0x4f6990, its first lines.
uint32_t NormalDialogDeadline(const NormalDialogTimes& w, int32_t timeout) {
    const bool turnOn = w.turn && w.turn->IsOn(w.turnWorld);
    if (!w.remoteOn && !turnOn && !w.goSolo) timeout = 0;
    uint32_t deadline;
    if (timeout > 1 && timeout < 20000)
        deadline = w.turnWorld.time() + uint32_t(timeout);
    else
        deadline = uint32_t(timeout);
    if (!deadline) {
        if (w.turn && w.turn->IsClose(w.turnWorld, 15000)) deadline = w.turnWorld.time() + 15000;
        if (!deadline && w.abortPopup && w.abortPopup()) deadline = w.turnWorld.time() + 15000;
    }
    if (w.gameOver) deadline = 0;
    return deadline;
}

}  // namespace h3::ui

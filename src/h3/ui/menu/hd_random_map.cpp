#include "h3/ui/menu/hd_random_map.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>

#include "h3/mod/options.h"
#include "h3/ui/hd_box.h"
#include "h3/ui/menu/lobby.h"
#include "h3/ui/menu/lobby_ids.h"
#include "h3/ui/menu/lobby_popups.h"
#include "h3/ui/screens/hd_backpack.h"
#include "h3/ui/screens/hero_screen.h"
#include "h3/ui/sprite.h"

namespace h3::ui::menu {

// ---- The template's limits ----

namespace {
constexpr int kSmallMap = 36, kSmallCells = kSmallMap * kSmallMap;
constexpr int kKnownSizes[] = {1, 2, 4, 8, 9, 16, 18, 32};
constexpr int kLargestSide = 252;  // a larger one level map becomes two levels
constexpr int kFirstZoneRow = 3, kMinColumn = 1, kMaxColumn = 2, kHumanColumn = 4;  // rmg.txt
constexpr int kNoMinimum = 33;
constexpr int kIslandsFactor = 2, kBothLevels = 2;
constexpr size_t kNameBuffer = 256;
constexpr double kHalf = 0.5;

bool Whole(float x) { return x <= float(int(x)); }
}  // namespace

HdTemplateInfo ReadHdTemplate(const res::TextTable& rmg, bool islands) {
    int least = kNoMinimum, most = 0, players = 0, zones = 0;
    const auto cell = [&rmg](size_t row, size_t column) { return rmg.HasCell(row, column) ? rmg.Cell(row, column) : ""; };
    for (size_t row = kFirstZoneRow; row < rmg.Rows(); ++row) {
        if (const char* min = cell(row, kMinColumn); *min) {  // the first zone of a template
            least = std::min(least, std::atoi(min));
            players = std::max(players, zones);
            zones = 0;
        }
        if (const char* max = cell(row, kMaxColumn); *max) most = std::max(most, std::atoi(max));
        if (cell(row, kHumanColumn)[0] == 'x') ++zones;
    }
    players = std::max(players, zones);
    if (islands) least *= kIslandsFactor, most *= kIslandsFactor;
    for (int size : kKnownSizes)
        if (least <= size) {
            least = size;
            break;
        }
    for (int i = int(std::size(kKnownSizes)) - 1; i >= 0; --i)
        if (kKnownSizes[i] <= most) {
            most = kKnownSizes[i];
            break;
        }
    return {players, least, most};
}

HdMapSide HdSideOf(int size) {
    const float one = float(std::sqrt(double(size * kSmallCells))), two = float(std::sqrt(double(size * kSmallCells / kBothLevels)));
    if (!Whole(one) && Whole(two)) return {int(two), 1};
    const int side = int(one + kHalf);
    if (side > kLargestSide) return {int(two + kHalf), 1};
    return {side, 0};
}

int HdSizeOf(int side, bool underground) {
    const float size = float(side * side) / float(kSmallCells);
    return size == float(int(size)) ? int(size) * (underground ? kBothLevels : 1) : 0;
}

std::string HdSizeName(int size) {
    struct Named {
        int size;
        const char* name;
    };
    static constexpr Named kNames[] = {{1, "S"}, {2, "S+U"}, {4, "M"}, {8, "M+U"}, {9, "L"}, {16, "XL"}, {18, "L+U"}, {32, "XL+U"}};
    for (const Named& n : kNames)
        if (n.size == size) return n.name;
    const HdMapSide s = HdSideOf(size);
    const std::string side = std::to_string(s.side);
    return side + "x" + side + (s.underground ? "+U" : "");
}

std::string HdTemplateLine(const std::string& name, const HdTemplateInfo& info) {
    std::string sizes = "?";
    if (info.maxSize >= info.minSize) {
        sizes = HdSizeName(info.minSize);
        if (info.maxSize != info.minSize) sizes += " - " + HdSizeName(info.maxSize);
    }
    return name + " {{{(" + std::to_string(info.players) + "p; " + sizes + ")}}}";
}

void SortHdTemplates(std::vector<std::string>& names) {
    std::sort(names.begin(), names.end(),
              [](const std::string& a, const std::string& b) { return _stricmp(a.c_str(), b.c_str()) < 0; });
    constexpr char kHota[] = "{[hota]}";
    for (size_t i = 0; i < names.size(); ++i)  // each to the front: the last one of them comes first
        if (_strnicmp(names[i].c_str(), kHota, sizeof kHota - 1) == 0)
            std::rotate(names.begin(), names.begin() + ptrdiff_t(i), names.begin() + ptrdiff_t(i) + 1);
}

void NormalizeHdTeams(HdTeams& teams, int count) {
    int8_t next = 0;
    for (int team = 0; team < int(teams.size()); ++team) {
        bool used = false;
        for (int i = 0; i < count; ++i)
            if (teams[size_t(i)] == team) teams[size_t(i)] = next, used = true;
        if (used) ++next;
    }
}

// ---- The names ----

std::string HdFileName(std::string name, char replacement) {
    for (char& c : name)
        if (std::strchr("\"*/:<>?\\|", c) && c) c = replacement;
    return name;
}

HdRandomMapNames NameHdRandomMap(const std::vector<std::string>& players, const std::tm& utc, const std::string& templateName) {
    // The title's parts begin with these bytes: the title itself, a player, the date and the template.
    constexpr char kTitle = 0x12, kPlayer = 1, kPart = 2;
    constexpr int kTmFirstYear = 1900;
    char date[kNameBuffer];
    std::snprintf(date, sizeof date, "%.4u.%.2u.%.2u %.2u;%.2u", unsigned(utc.tm_year + kTmFirstYear), unsigned(utc.tm_mon + 1),
                  unsigned(utc.tm_mday), unsigned(utc.tm_hour), unsigned(utc.tm_min));
    HdRandomMapNames names;
    names.title = kTitle;
    for (const std::string& p : players) {
        if (!names.file.empty()) names.file += ",";
        names.file += p;
        names.title += kPlayer + p;
    }
    names.file = HdFileName(names.file + " " + date + " " + templateName);
    names.title += std::string(1, kPart) + date + std::string(1, kPart) + templateName;
    return names;
}

std::string HdDayCopyPath(const std::string& title, bool folders, bool hotSeat, const std::string& own, const HdDay& date,
                          const std::string& suffix, const HdLocalDate& toLocal) {
    const std::string place = HdTitleInPath(HdFileName(title.empty() ? "Unnamed" : title), folders, own, toLocal);
    return place + (folders ? hotSeat ? "\\[hotseat] " : "\\" : " ") + std::to_string(date.month) + std::to_string(date.week) +
           std::to_string(date.day) + suffix;
}

bool HdOffersDay(int mode, bool hotSeat, bool saved) {
    constexpr int kSaveWindow = 2;
    return mode == kSaveWindow && hotSeat && !saved;
}
std::string HdDayName(const HdDay& date) {
    return std::to_string(date.month) + std::to_string(date.week) + std::to_string(date.day) + " M";
}
bool HdNamedByPlayer(const std::string& filename) { return filename != "NEWGAME.gm1"; }

std::string HdTitleInPath(const std::string& title, bool folder, const std::string& own, const HdLocalDate& toLocal) {
    constexpr size_t kLongest = 0xf7, kNameSize = 0x11, kFirstName = 2;
    constexpr char kPlayer = 1, kPart = 2, kLastControl = 0x1f;
    if (title.compare(0, kFirstName, "\x12\x01") != 0) return HdFileName(title.substr(0, kLongest));
    const auto at = [&title](size_t i) { return i < title.size() ? title[i] : '\0'; };
    const char separator = folder ? '\\' : ' ';
    std::string out = folder ? "Random" : "";
    std::vector<std::string> names;
    std::string name;
    size_t i = kFirstName;
    bool ended = false, date = false;
    while (name.size() < kNameSize && !ended && !date) {
        const char c = at(i);
        if (c == '\0') {
            ended = true;  // a name cut by the end is not counted
            break;
        }
        ++i;
        if (c == kPlayer || c == kPart) {
            names.push_back(name);
            name.clear();
            date = c == kPart;
        } else {
            name += HdFileName(std::string(1, c), '-');
        }
    }
    bool first = true;
    for (const std::string& n : names) {
        if (_stricmp(n.c_str(), own.c_str()) == 0) continue;
        out += (first ? separator : ',') + n;
        first = false;
    }
    if (!ended) {
        std::array<std::string, kHdDateNumbers> digits;
        for (size_t number = 0; number < kHdDateNumbers && digits[number].size() < kHdDateNumbers;) {
            const char c = at(i);
            if (c < '0' || c > '9') ++number;
            else digits[number] += c;
            if (at(i + 1) == '\0') {
                ended = true;
                ++i;
                break;
            }
            if (uint8_t(at(i + 1)) <= kLastControl) {
                i += kFirstName;
                break;
            }
            ++i;
        }
        enum : size_t { kYear, kMonth, kDay, kHour, kMinute };
        HdDate d{};
        for (size_t k = 0; k < kHdDateNumbers; ++k) d[k] = std::atoi(digits[k].c_str());
        toLocal(d);
        char text[kNameBuffer];
        std::snprintf(text, sizeof text, "%.4u.%.2u.%.2u %.2u;%.2u", unsigned(d[kYear]), unsigned(d[kMonth]), unsigned(d[kDay]),
                      unsigned(d[kHour]), unsigned(d[kMinute]));
        out += separator + std::string(text);
    }
    if (folder && !ended) out += " " + HdFileName(title.substr(std::min(i, title.size())));
    return out.substr(0, kLongest);
}

namespace {

// HD's widgets of the random map's page.
constexpr int kTemplateBack = 7000, kTemplateBorder = 7001, kTemplateName = 7002, kTemplateLabel = 7003, kTeamsLabel = 7004,
              kTeamsButton = 7005, kRoadsLabel = 7006, kRoadTick0 = 7007, kRoadPicture0 = 7010, kLastHdWidget = 7012;
constexpr int kTextTeamNumber = 657, kTextTeamsCaption = 658, kTextHeroCaption = 78, kTextSpecialtyCaption = 79;
constexpr int kIslands = 2;  // randomMapOptions[kOptWater]
constexpr int kScanEnter = 0x1c;
constexpr uint32_t kLeftMiddle = 4, kMiddle = 5;
constexpr const char* kSmall = "smalfont.fnt";
constexpr const char* kMedium = "medfont.fnt";
constexpr int kWhole = kStActive | kStDrawn;
constexpr int kYellow = 7;
constexpr int kFramesOfTown = 2, kFirstTownFrame = 2;
constexpr int TownFrame(int town) { return town * kFramesOfTown + kFirstTownFrame; }  // itpa.def
struct Area {
    int x, y, w, h;
};

void SetShown(Widget* w, bool on) {
    if (w) w->SendMessage(on ? kCmdSetStatus : kCmdClearStatus, kWhole);
}
void Click(Ui& ui) {
    if (ui.clickSample) ui.host->ClickSound();
}
std::string Text(const char* key, const char* english) { return screens::HdWindowText(key, english); }

// HD's 0x01005390: a picture of its own size.
BitmapBorder* AddPicture(Window& w, int x, int y, int id, const char* name) {
    BitmapBorder* b = w.Own(std::make_unique<BitmapBorder>(w.ui, x, y, 0, 0, id, name, kPictureBorder));
    if (b->image) b->width = int16_t(b->image->pcx.width), b->height = int16_t(b->image->pcx.height);
    return b;
}
IconWidget* AddIcon(Window& w, int x, int y, int id, const char* def, int frame) {
    IconWidget* i = w.Own(std::make_unique<IconWidget>(w.ui, x, y, 0, 0, id, def, frame, 0, false, 0, IconWidget::kPlain));
    if (i->sprite) i->width = int16_t(i->sprite->width), i->height = int16_t(i->sprite->height);
    return i;
}
TextWidget* AddText(Window& w, int x, int y, int width, int height, int id, const std::string& text, uint32_t align,
                    const char* font = kSmall, int colour = 1) {
    return w.Own(std::make_unique<TextWidget>(w.ui, x, y, width, height, text.c_str(), font, colour, id, align, 0, 0));
}
TextWidget* AddText(Window& w, const Area& at, const std::string& text, uint32_t align, const char* font = kSmall, int colour = 1) {
    return AddText(w, at.x, at.y, at.w, at.h, 0, text, align, font, colour);
}
void AddButton(Window& w, int x, int y, int id, const char* def, int key) {
    Button* b = w.Own(std::make_unique<Button>(w.ui, x, y, 0, 0, id, def, 0, 1, false, key, kButtonStyle));
    if (b->icon) b->width = int16_t(b->icon->width), b->height = int16_t(b->icon->height);
}
constexpr int kSides = 2;
int Middle(int whole, int part) { return (whole - part) / kSides; }
int SurfaceX(const Window& w) { return w.x + (w.fullScreen ? 0 : Layout().centerX); }
int SurfaceY(const Window& w) { return w.y + (w.fullScreen ? 0 : Layout().centerY); }

// ---- The list of templates (0x010c14e0) ----

class TemplateList : public screens::AdvPopup {
public:
    static constexpr int kW = 0xe8, kH = 0x1c4, kRows = 18;
    TemplateList(screens::ScreenWorld& world, HdScenarioSetup& setup, int atX, int atY)
        : AdvPopup(world, atX, atY, kW, kH, kWinSaveBackground), setup_(setup) {
        fullScreen = true;
        exitCommand = 0;  // HD's vtable 0x011149e0 (hd_adv_menu.cpp)
        mark_ = ui.GetBitmap816("List10Sl.pcx");
        Own(std::make_unique<Border>(ui, -atX, -atY, Layout().w, Layout().h, kOutside, 0));
        Own(std::make_unique<BitmapBorder>(ui, 0, 0, kW, kH, kOutside, "List18Bk.pcx", kPictureBorder));
        rows_ = std::min(int(setup.lines.size()), kRows);
        for (int i = 0; i < rows_; ++i) AddText(*this, kTextX, i * kRowH, kTextW, kRowH, kRow0 + i, setup.lines[size_t(i)], kLeftMiddle);
        slider_ = Own(std::make_unique<Slider>(ui, kSliderAt.x, kSliderAt.y, kSliderAt.w, kSliderAt.h, kSlider, int(setup.lines.size()) - rows_ + 1, &Moved,
                                               Slider::kBlue, kRows, false));
        for (Widget* wd : widgets) AddWidget(wd, -1);
        if (rows_ < kRows) slider_->Enable(false);
    }
    ~TemplateList() override {
        if (mark_) ui.Dispose(mark_);
    }
    int WindowHandler(Message& msg) override {
        const int result = AdvPopup::WindowHandler(msg);
        if (msg.id == kMsgWidget) {
            const int id = msg.codeY;
            if ((msg.codeX == kEvSelect || msg.codeX == kEvRightSelect) && id == kOutside) return ExitDialog(msg);
            if (msg.codeX == kEvSelect && id >= kRow0 && id < kRow0 + rows_) {
                Click(ui);
                setup_.chosen = id - kRow0 + slider_->currentState;
                return ExitDialog(msg);
            }
        } else if (msg.id == kMsgMouseMove) {
            if (const int row = RowAt(msg.mouseX, msg.mouseY); row >= 0) {
                DrawWindow(false, kAllWidgetsLow, kAllWidgetsHigh);
                Mark(row);
                ui.wm->UpdateScreen();
            }
        }
        return result;
    }

private:
    enum : int { kOutside = 6, kRow0 = 10, kSlider = 0x28 };
    static constexpr int kTextX = 6, kTextW = 0xe9, kRowH = 0x19, kHitLeft = 0x19, kMarkX = -5, kMarkY = 1;
    static constexpr Area kSliderAt = {0xd6, 2, 0x10, 0x1c0};
    static void Moved(int state, Window* parent) {
        auto& w = static_cast<TemplateList&>(*parent);
        for (int i = 0; i < w.rows_; ++i)
            static_cast<TextWidget*>(w.GetWidget(kRow0 + i))->SetText(w.setup_.lines[size_t(i + state)].c_str());
        w.DrawWindow(false, kAllWidgetsLow, kAllWidgetsHigh);
        int mx = 0, my = 0;
        w.ui.host->MouseCoords(mx, my);
        if (const int row = w.RowAt(mx, my); row >= 0) w.Mark(row);
        w.ui.wm->UpdateScreen();
    }
    int RowAt(int mx, int my) const {
        const int left = x + kTextX - kHitLeft;
        if (mx < left || mx > left + kTextW) return -1;
        for (int i = 0; i < rows_; ++i)
            if (const int top = y + i * kRowH; my >= top && my <= top + kRowH) return i;
        return -1;
    }
    void Mark(int row) {
        if (mark_)
            DrawPcx8(mark_->pcx, 0, 0, mark_->pcx.width, mark_->pcx.height, ui.Screen(), x + kTextX + kMarkX,
                     y + row * kRowH + kMarkY, true);
    }
    HdScenarioSetup& setup_;
    res::Pcx8Resource* mark_ = nullptr;
    Slider* slider_ = nullptr;
    int rows_ = 0;
};

// ---- The teams (0x010c1b00, its handler 0x010c1920) ----

class TeamsWindow : public screens::AdvPopup {
public:
    static constexpr int kCell = 0x1f, kSide = 0x20, kTop = 0x20, kTitleH = 0x2a, kNameW = 0x44, kFlagX = 0xb, kFlagY = 8, kLeastCells = 0x3f, kButtons = 0x6c;
    static constexpr int kButtonsUp = 0x48, kAcceptLeft = 0x46, kCancelRight = 4;
    static int W(int seats) { return std::max(seats * kCell, kLeastCells) + kNameW + kSide + kSide; }
    static int H(int seats) { return kTop + kTop + kTop + kButtons + seats * kCell; }
    TeamsWindow(screens::ScreenWorld& world, HdTeams& teams, std::vector<int> seats)
        : AdvPopup(world, Middle(Layout().w, W(int(seats.size()))), Middle(Layout().h, H(int(seats.size()))), W(int(seats.size())),
                   H(int(seats.size())), kWinSaveBackground | kWinShadowed),
          teams_(teams), edited_(teams), seats_(std::move(seats)) {
        fullScreen = true;
        exitCommand = 0;
        const int n = int(seats_.size());
        NormalizeHdTeams(edited_, n);
        Own(std::make_unique<HdBox>(ui, 0, 0, width, height, 0));
        AddText(*this, 0, kTop, width, kTitleH, 0, world.General(kTextTeamsCaption), 1, kMedium);
        for (int team = 0; team < n; ++team) {
            const int rowY = kTop + kTitleH + team * kCell;
            char name[kNameBuffer];
            std::snprintf(name, sizeof name, world.General(kTextTeamNumber), team + 1);
            AddText(*this, kSide, rowY, kNameW, kCell, 0, name, kLeftMiddle);
            for (int i = 0; i < n; ++i)
                Own(std::make_unique<BitmapBorder>(ui, kSide + kNameW + i * kCell, rowY, kCell, kCell, kCell0 + team * kCellsInRow + i,
                                                   "TeamPlSl.pcx", kPictureBorder));
        }
        for (int team = 0; team < n; ++team)
            for (int i = 0; i < n; ++i)
                if (edited_[size_t(seats_[size_t(i)])] == team) AddIcon(*this, FlagX(i), FlagY(team), kFlag0 + i, "itgflags.def", seats_[size_t(i)]);
        AddButton(*this, Middle(width, 0) - kAcceptLeft, height - kButtonsUp, kAccept, "CAMPCHK.def", kScanEnter);
        AddButton(*this, Middle(width, 0) + kCancelRight, height - kButtonsUp, kCancel, "CAMPCAN.def", 1);
        for (Widget* wd : widgets) AddWidget(wd, -1);
    }
    int WindowHandler(Message& msg) override {
        const int result = AdvPopup::WindowHandler(msg);
        if (msg.id != kMsgWidget) return result;
        const int cell = msg.codeY - kCell0;
        if (msg.codeX == kEvSelect && cell >= 0 && cell <= kLastCell) {
            Click(ui);
            const int team = cell / kCellsInRow, i = cell % kCellsInRow;
            if (Widget* flag = GetWidget(kFlag0 + i)) flag->x = int16_t(FlagX(i)), flag->y = int16_t(FlagY(team));
            DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
            if (size_t(i) < seats_.size()) edited_[size_t(seats_[size_t(i)])] = int8_t(team);
        } else if (msg.codeX == kEvDeselect && msg.codeY == kAccept) {
            NormalizeHdTeams(edited_, int(seats_.size()));
            teams_ = edited_;
            return ExitDialog(msg);
        } else if (msg.codeX == kEvDeselect && msg.codeY == kCancel) {
            return ExitDialog(msg);
        }
        return result;
    }

private:
    enum : int { kAccept = 1, kCancel = 2, kCell0 = 100, kFlag0 = 200, kCellsInRow = 10, kLastCell = 77 };
    static int FlagX(int i) { return kSide + kNameW + kFlagX + i * kCell; }
    static int FlagY(int team) { return kTop + kTitleH + kFlagY + team * kCell; }
    HdTeams& teams_;
    HdTeams edited_;
    std::vector<int> seats_;
};

// ---- The larger information about a hero (0x010b72a0) ----

class HeroInfoWindow : public screens::AdvPopup {
public:
    static constexpr int kW = 0x1dd, kH = 0x1e2;
    HeroInfoWindow(screens::ScreenWorld& world, int id)
        : AdvPopup(world, Middle(Layout().w, kW), Middle(Layout().h, kH), kW, kH, kWinSaveBackground | kWinShadowed) {
        fullScreen = true;
        const game::HeroTables& t = *world.heroTables;
        if (id < 0 || size_t(id) >= world.game->heroes.size() || size_t(id) >= t.heroes->size()) {
            world.Refuse(__LINE__);
            return;
        }
        const game::HeroState& hero = world.game->heroes[size_t(id)];
        const game::HeroInfo& info = (*t.heroes)[size_t(id)];
        const auto line = [&](int i) { return screens::TextLine(world.db->texts, game::TextFileId::HeroScreen, i); };
        AddPicture(*this, 0, 0, 0, "HStInf.pcx");
        AddPicture(*this, kPortraitAt, kPortraitAt, 0, world.Portrait(hero.picture, true));
        AddText(*this, kName, hero.name, kMiddle, "bigfont.fnt", kYellow);
        AddText(*this, kClass, screens::HeroClassName(world, hero), kMiddle, kMedium);
        constexpr int kSkillFrames[] = {0, 1, 2, 5};
        for (int i = 0; i < game::kPrimarySkillCount; ++i) {
            const int at = i * kSkillStep;
            AddText(*this, kSkillName.x + at, kSkillName.y, kSkillName.w, kSkillName.h, 0, line(1 + i), kMiddle);
            AddIcon(*this, kSkillIconX + at, kSkillIconY, 0, "pskil42.def", kSkillFrames[i]);
            AddText(*this, kSkillValue.x + at, kSkillValue.y, kSkillValue.w, kSkillValue.h, 0, std::to_string(hero.primarySkill[i]), kMiddle);
        }
        AddText(*this, kBiography, screens::TextLine(world.db->texts, game::TextFileId::HeroBios, id), 0);
        AddIcon(*this, kSpecialtyX, kSpecialtyY, 0, "UN44.def", id);
        AddArmy(info);
        AddSkills(hero);
        const char* shortText = screens::SpecialtyShortText(world, hero);
        const char* longText = screens::SpecialtyDescriptionText(world, hero);
        AddText(*this, kSpecialtyCaption, line(kSpecialtyLine), kLeftMiddle);
        AddText(*this, kSpecialtyName, shortText ? shortText : "", kLeftMiddle);
        AddText(*this, kSpecialtyText, longText ? longText : "", 0);
        const auto caption = [&](int atY, const char* key, const char* english) {
            AddText(*this, kCaptionX, atY, kCaptionW, kCaptionH, 0, Text(key, english), kLeftMiddle, kSmall, kYellow);
        };
        caption(kSkillsY, "hd.hero.secondarySkills", "Second Skills");
        caption(kArmyY, "hd.hero.startingArmy", "Starting Army");
        caption(kMachineY, "hd.hero.warMachine", "War Machine");
        caption(kBookY, "hd.hero.spellBook", "Spell Book");
        AddSpellBook(hero);
        for (Widget* wd : widgets) AddWidget(wd, -1);
    }

private:
    static constexpr int kPortraitAt = 0x13, kSkillStep = 0x46, kSkillIconX = 0x20, kSkillIconY = 0x6f;
    static constexpr Area kName = {0x52, 0x16, 0xd6, 0x1e}, kClass = {0x52, 0x34, 0xd6, 0x1e}, kSkillName = {0x12, 0x59, 0x46, 0x12},
        kSkillValue = {0x1f, 0x9c, 0x2d, 0x12}, kBiography = {0x15, 0xb8, 0x113, 0x82}, kSpecialtyCaption = {0x48, 0x146, 0xe2, 0x15},
        kSpecialtyName = {0x48, 0x15b, 0xe2, 0x15}, kSpecialtyText = {0x16, 0x17a, 0x112, 0x56};
    static constexpr int kSpecialtyX = 0x12, kSpecialtyY = 0x145, kSpecialtyLine = 5;  // HeroScrn.txt
    // The right column.
    static constexpr int kCaptionX = 0x144, kCaptionW = 0x82, kCaptionH = 0x18, kSkillsY = 0x15, kArmyY = 0x9d, kMachineY = 0x101,
                         kBookY = 0x156, kStackY = 0xc1, kCountY = 0xea, kCountW = 0x2b, kCountH = 0x10, kMachineIconY = 0x121,
                         kBookIconY = 0x177, kSpellY = 0x1a9, kSmallIconX = 0x13e, kRightTextH = 0x2b, kSkillTextW = 0x58,
                         kSkillTextH = 0x16, kSkillNameDown = 0x15, kBookTextW = 0x55, kSpellTextW = 0x56, kSpellTextH = 0x23;
    static constexpr int kCreatureFrame0 = 2;  // CPRSMALL.def
    static constexpr int kRightX = 0x140, kRightTextX = 0x174, kStackX[] = {0x142, 0x173, 0x1a5}, kCountX[] = {0x13d, 0x16e, 0x1a0};
    void AddStack(int place, const game::HeroInfo& info, int slot) {
        AddIcon(*this, kStackX[place], kStackY, 0, "CPRSMALL.def", info.armyType[slot] + kCreatureFrame0);
        std::string count = std::to_string(info.armyLow[slot]);
        if (info.armyLow[slot] != info.armyHigh[slot]) count += "-" + std::to_string(info.armyHigh[slot]);
        AddText(*this, kCountX[place], kCountY, kCountW, kCountH, 0, count, kMiddle);
    }
    void AddArmy(const game::HeroInfo& info) {
        constexpr int kCatapult = 0x91, kLastMachine = 0x95, kBallista = 0x92, kTent = 0x93, kCart = 0x94;
        constexpr int kBallistaArtifact = 4, kCartArtifact = 5, kTentArtifact = 6, kThirdStack = 2;
        if (info.armyType[0] >= 0) AddStack(0, info, 0);
        const int second = info.armyType[1];
        if (second < kCatapult || second > kLastMachine) {
            if (second >= 0) AddStack(1, info, 1);
            if (info.armyType[kThirdStack] >= 0) AddStack(kThirdStack, info, kThirdStack);
            return;
        }
        if (info.armyType[kThirdStack] >= 0) AddStack(1, info, kThirdStack);
        const int artifact = second == kBallista ? kBallistaArtifact : second == kTent ? kTentArtifact : second == kCart ? kCartArtifact : -1;
        if (artifact < 0) return;
        AddIcon(*this, kRightX, kMachineIconY, 0, "artifact.def", artifact);
        AddText(*this, kRightTextX, kMachineIconY + 1, kSkillTextW, kRightTextH, 0, world.db->artifacts[size_t(artifact)].name, kLeftMiddle);
    }
    void AddSkills(const game::HeroState& hero) {
        constexpr int kShown = 3, kStep = 0x33, kY = 0x35, kX = 0x171;
        for (int i = 0; i < game::kSecondarySkillCount && hero.secSkillPosition[i] < kShown; ++i) {  // HD's loop ends at a third skill
            if (!hero.secSkillPosition[i]) continue;
            const int atY = (hero.secSkillPosition[i] - 1) * kStep + kY, level = hero.secSkill[i];
            AddIcon(*this, kSmallIconX, atY, 0, "Secskill.def", (i + 1) * game::kSkillMasteryCount - 1 + level);
            AddText(*this, kX, atY, kSkillTextW, kSkillTextH, 0, screens::TextLine(world.db->texts, game::TextFileId::SkillLevelNames, std::max(level - 1, 0)),
                    kLeftMiddle);
            AddText(*this, kX, atY + kSkillNameDown, kSkillTextW, kSkillTextH, 0, world.db->secondarySkills[size_t(i)].name, kLeftMiddle);
        }
    }
    void AddSpellBook(const game::HeroState& hero) {
        constexpr int kBookSlot = 17;
        if (hero.bodyArtifacts[kBookSlot].id != 0) return;
        AddIcon(*this, kRightX, kBookIconY, 0, "Artifact.def", 0);
        AddText(*this, kRightTextX, kBookIconY, kBookTextW, kRightTextH, 0, Text("hd.hero.inStock", ""), kLeftMiddle);
        for (int i = 0; i < game::kHeroSpellCount; ++i)
            if (hero.learnedSpells[i]) {
                AddIcon(*this, kSmallIconX, kSpellY, 0, "SpellInt.def", i + 1);
                AddText(*this, kRightTextX, kSpellY + 1, kSpellTextW, kSpellTextH, 0, world.db->spells[size_t(i)].name, kLeftMiddle);
                break;
            }
    }
};

// ---- The choice of a town and a hero (0x010b90e0, its handler 0x010b9aa0) ----

class SeatChoice : public screens::AdvPopup {
public:
    static constexpr int kTownsW = 0xbc, kHeroesW = kTownsW + 0x34, kH = 0xd4, kBetween = 9;
    SeatChoice(LobbyWindow& lobby, int seat, std::vector<int> towns, bool heroes, int atX, int atY)
        : AdvPopup(lobby.lw.Screens(), 0, 0, Layout().w, Layout().h, 0), withHeroes(heroes), boxX(atX), boxY(atY), lobby_(lobby),
          seat_(seat), towns_(std::move(towns)) {
        fullScreen = true;
        exitCommand = 0;
        Own(std::make_unique<Border>(ui, 0, 0, width, height, kOutside, 0));
        MakeTowns();
        LobbyPlayer& p = Seat();
        if (towns_.size() == 1 && p.townIndex == -1) p.townIndex = towns_[0];
        if (withHeroes) MakeHeroes();
        for (Widget* wd : widgets) AddWidget(wd, -1);
        for (int i = 0; i < kHeroes; ++i) SetShown(GetWidget(kHero0 + i), false);
        ChooseTown(p.townIndex);
    }
    int WindowHandler(Message& msg) override {
        const int result = AdvPopup::WindowHandler(msg);
        if (msg.id != kMsgWidget) return result;
        const int id = msg.codeY;
        const bool town = id >= kTown0 - 1 && id < kTown0 + game::kTownTypeCount;
        const bool hero = id >= kHero0 - 1 && id < kHero0 + Seat().availableHeroesCount;
        if (msg.codeX == kEvRightSelect) {
            if (id == kTownMark || (town && id >= kTown0)) {
                if (const int t = id == kTownMark ? Seat().townIndex : id - kTown0; t != -1) lobby_.ShowTownPopup(t);
            } else if (id == kHeroMark || (hero && id >= kHero0)) {
                if (const int h = id == kHeroMark ? Seat().heroIndex : id - kHero0; h != -1)
                    lobby_.ShowHdHeroPopup(Seat().availableHeroes[size_t(h)]);
            }
            return result;
        }
        if (msg.codeX == kEvSelect) {
            if (town) Click(ui), ChooseTown(id - kTown0), DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
            if (hero) Click(ui), ChooseHero(id - kHero0), DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
            if (id == kTownMark || id == kHeroMark) Click(ui);
            if (id == kOutside) return ExitDialog(msg);
        } else if (msg.codeX == kEvDeselect) {
            // The click on a town ends the choice when there is no hero to choose, on a hero always.
            const bool done = town ? !(withHeroes && Seat().availableHeroesCount) : hero || id == kHeroMark;
            if (done) return ExitDialog(msg);
        }
        return result;
    }
    bool withHeroes;
    int boxX, boxY;

private:
    enum : int {
        kRandomTown = 999, kTown0 = 1000, kRandomHero = 2999, kHero0 = 3000, kTownMark = 5000, kHeroMark = 0x1544, kOutside = 9999
    };
    static constexpr int kInside = 0x12, kStepX = 0x34, kStepY = 0x24, kRows = 5, kTownColumns = 3, kHeroColumns = 4, kHeroes = 16;
    LobbyPlayer& Seat() { return lobby_.PlayerOrComputer(seat_); }
    void MakeGrid(int left, int w, int columns, int randomId, const char* randomPicture) {
        Own(std::make_unique<HdBox>(ui, left, boxY, w, kH, 0));
        for (int row = 0; row < kRows; ++row)
            for (int column = 0; column < columns; ++column)
                AddPicture(*this, left + kInside + column * kStepX, boxY + kInside + row * kStepY, 0, "48x32bFr.pcx");
        AddPicture(*this, left + kInside, boxY + kInside, randomId, randomPicture);
    }
    void MakeTowns() {
        MakeGrid(boxX, kTownsW, kTownColumns, kRandomTown, "HPSRAND0.pcx");
        const int firstRow = towns_.size() > 1;
        for (size_t i = 0; i < towns_.size(); ++i)
            AddIcon(*this, boxX + kInside + int(i) % kTownColumns * kStepX, boxY + kInside + (int(i) / kTownColumns + firstRow) * kStepY,
                    kTown0 + towns_[i], "itpa.def", TownFrame(towns_[i]));
        AddPicture(*this, 0, 0, kTownMark, "HPSYYY.pcx");
    }
    void MakeHeroes() {
        const int left = boxX + kTownsW + kBetween;
        MakeGrid(left, kHeroesW, kHeroColumns, kRandomHero, "HPSRAND1.pcx");
        for (int i = 0; i < kHeroes; ++i)
            AddPicture(*this, left + kInside + i % kHeroColumns * kStepX, boxY + kInside + (i / kHeroColumns + 1) * kStepY, kHero0 + i,
                       world.Portrait(0, false));
        AddPicture(*this, 0, 0, kHeroMark, "HPSYYY.pcx");
    }
    void MoveMark(int mark, int to) {
        Widget* m = GetWidget(mark);
        const Widget* w = GetWidget(to);
        if (m && w) m->x = w->x, m->y = w->y;
    }
    // The face of another seat.
    bool Taken(int face) {
        for (int i = 0; i < game::kPlayerCount; ++i) {
            const LobbyPlayer& p = lobby_.PlayerOrComputer(i);
            if (i != seat_ && p.heroIndex != -1 && p.availableHeroes[size_t(p.heroIndex)] == face) return true;
        }
        return false;
    }
    void ChooseTown(int town) {  // 0x010b8d10
        LobbyPlayer& p = Seat();
        const bool changed = p.townIndex != town;
        if (changed) {
            p.townIndex = town;
            p.heroIndex = -1;
            lobby_.MakeHeroFilter();
            lobby_.CheckFaces();
        }
        for (int i = 0; i < kHeroes; ++i) {
            auto* w = static_cast<BitmapBorder*>(GetWidget(kHero0 + i));
            if (!w) break;
            const bool there = town >= 0 && i < p.availableHeroesCount;
            if (there) w->SetImage(world.Portrait(world.game->heroes[size_t(p.availableHeroes[size_t(i)])].picture, false));
            SetShown(w, there && !Taken(p.availableHeroes[size_t(i)]));
        }
        MoveMark(kTownMark, kTown0 + town);
        ChooseHero(changed ? -1 : p.heroIndex);
    }
    void ChooseHero(int index) {  // 0x010b8b60
        LobbyPlayer& p = Seat();
        if (p.heroIndex != index) p.heroIndex = index != -1 && Taken(p.availableHeroes[size_t(index)]) ? -1 : index;
        MoveMark(kHeroMark, kHero0 + index);
    }
    LobbyWindow& lobby_;
    int seat_;
    std::vector<int> towns_;
};

// The window under it, for the shadows (0x010ba1a0).
class UnderSeatChoice : public screens::AdvPopup {
public:
    explicit UnderSeatChoice(SeatChoice& window)
        : AdvPopup(window.world, 0, 0, Layout().w, Layout().h, kWinSaveBackground), top_(window) {
        fullScreen = true;
        exitCommand = 0;
    }
    int WindowHandler(Message& msg) override {
        ui.wm->HdShadow(top_.boxX, top_.boxY, SeatChoice::kTownsW, SeatChoice::kH);
        if (top_.withHeroes)
            ui.wm->HdShadow(top_.boxX + SeatChoice::kTownsW + SeatChoice::kBetween, top_.boxY, SeatChoice::kHeroesW, SeatChoice::kH);
        top_.DoModal(false);
        return ExitDialog(msg);
    }

private:
    SeatChoice& top_;
};

}  // namespace

// ---- The lobby's window ----

namespace {
// randomMapOptions: -1 is "random"; the size a side, the levels 1 or 2.
enum Option : size_t { kOptSize = 0, kOptLevels = 1, kOptHumans = 2, kOptComputers = 4, kOptWater = 6, kOptMonsters = 7 };
constexpr int kTwoLevels = 2, kTwoPlayers = 2, kNormalMonsters = 2;
// The template's row and what HD puts in the places of the rows it needs no more.
constexpr Area kTemplateBackAt = {0x39, 0x37, 0, 0}, kTemplateLabelAt = {0x39, 0x37, 0x66, 0x14}, kTemplateBorderAt = {0xa1, 0x38, 0xe8, 0x14},
    kTemplateNameAt = {0xa8, 0x38, 0xdc, 0x14};
constexpr int kTeamsButtonX = 5, kTeamsButtonY = 6, kTickY = 3;
}  // namespace

bool LobbyWindow::HdSetupOn() const { return mod::Current().hd.scenarioSetup && !loadMode && !saveMode; }
bool LobbyWindow::HdPlusStartPage() { return mod::Current().hd.scenarioSetup && mod::Current().hd.plus; }

// The settings of the last run and the list of templates; once a run.
void LobbyWindow::LoadHdSetup() {
    HdScenarioSetup& s = lobby.hdSetup;
    if (s.loaded) return;
    s.loaded = true;
    s.settings = lw.host->LoadScenarioSettings();
    s.chosen = s.Get(HdScenarioSetup::kTemplate, 0);
    for (size_t i = 0; i < s.roads.size(); ++i)
        s.roads[i] = s.Get(HdScenarioSetup::Setting(HdScenarioSetup::kRoads + i), 1) != 0;
    s.templates = lw.host->HdTemplates();
    SortHdTemplates(s.templates);
    s.templates.insert(s.templates.begin(), Text("hd.lobby.defaultTemplate", "default"));
    if (s.chosen < 0 || size_t(s.chosen) >= s.templates.size()) s.chosen = 0;
}

// 0x010c0bf0, 0x010c2e90.
void LobbyWindow::MakeHdTemplateLines() {
    HdScenarioSetup& s = lobby.hdSetup;
    const bool islands = randomMapOptions[kOptWater] == kIslands;
    s.lines.assign(1, s.templates[0]);
    for (size_t i = 1; i < s.templates.size(); ++i) {
        res::TextTable rmg;
        lw.host->ReadRmgTable(s.templates[i], rmg);
        s.lines.push_back(HdTemplateLine(s.templates[i], ReadHdTemplate(rmg, islands)));
    }
    ReadHdTemplateInfo();
}

void LobbyWindow::ReadHdTemplateInfo() {
    HdScenarioSetup& s = lobby.hdSetup;
    res::TextTable rmg;
    lw.host->ReadRmgTable(s.chosen ? s.Template() : std::string(), rmg);
    s.info = ReadHdTemplate(rmg, randomMapOptions[kOptWater] == kIslands);
}

// 0x010b1d00: the page's choices of the last game; the teams' rows stay the original's.
void LobbyWindow::TakeHdSettings() {
    const HdScenarioSetup& s = lobby.hdSetup;
    randomMapOptions[kOptSize] = std::min(s.Get(HdScenarioSetup::kSize, kLobbyMapMedium), kLobbyMapXLarge);
    randomMapOptions[kOptLevels] = s.Get(HdScenarioSetup::kLevels, kTwoLevels);
    randomMapOptions[kOptHumans] = s.Get(HdScenarioSetup::kHumans, kTwoPlayers);
    randomMapOptions[kOptComputers] = s.Get(HdScenarioSetup::kComputers, 0);
    randomMapOptions[kOptWater] = s.Get(HdScenarioSetup::kWater, 0);
    randomMapOptions[kOptMonsters] = s.Get(HdScenarioSetup::kMonsters, kNormalMonsters);
}

// 0x010b1900, after a game began.
void LobbyWindow::KeepHdSettings() {
    HdScenarioSetup& s = lobby.hdSetup;
    const size_t had = s.settings.size();
    s.settings.resize(std::max<size_t>(had, HdScenarioSetup::kSettings), 0);
    s.settings[HdScenarioSetup::kDifficulty] = SetupI8(lobby.setup, setup::kDifficulty);
    if (randomMapSelected || had < HdScenarioSetup::kTemplate) {
        constexpr size_t kKept = HdScenarioSetup::kTemplate - HdScenarioSetup::kSize;
        const std::array<int32_t, kKept> own = {randomMapOptions[kOptSize], randomMapOptions[kOptLevels], randomMapOptions[kOptHumans],
                                            randomMapOptions[kOptComputers], randomMapOptions[kOptWater], randomMapOptions[kOptMonsters]};
        constexpr std::array<int32_t, kKept> kFirst = {kLobbyMapMedium, kTwoLevels, kTwoPlayers, 0, 0, kNormalMonsters};
        const auto& values = randomMapSelected ? own : kFirst;
        std::copy(values.begin(), values.end(), s.settings.begin() + HdScenarioSetup::kSize);
    }
    s.settings[HdScenarioSetup::kTemplate] = s.chosen;
    for (size_t i = 0; i < s.roads.size(); ++i) s.settings[HdScenarioSetup::kRoads + i] = s.roads[i];
    lw.host->SaveScenarioSettings(s.settings);
}

// 0x010bda90 after the constructor.
void LobbyWindow::CreateHdSetupWidgets() {
    if (!HdSetupOn()) return;
    const HdScenarioSetup& s = lobby.hdSetup;
    std::vector<Widget*> added;
    const auto add = [&](Widget* w) { added.push_back(w); };
    const auto text = [&](const Widget* place, int id, const std::string& t, int colour) {
        add(AddText(*this, place->x, place->y, place->width, place->height, id, t, kLeftMiddle, kSmall, colour));
    };
    add(AddPicture(*this, kTemplateBackAt.x, kTemplateBackAt.y, kTemplateBack, "RmgTTBk.pcx"));
    add(AddText(*this, kTemplateLabelAt.x, kTemplateLabelAt.y, kTemplateLabelAt.w, kTemplateLabelAt.h,
                kTemplateLabel, Text("hd.lobby.template", "Template:"), kMiddle));
    add(Own(std::make_unique<BitmapBorder>(ui, kTemplateBorderAt.x, kTemplateBorderAt.y, kTemplateBorderAt.w, kTemplateBorderAt.h,
                                               kTemplateBorder, "DrDoCoBk.pcx", kPictureBorder)));
    add(AddText(*this, kTemplateNameAt.x, kTemplateNameAt.y, kTemplateNameAt.w, kTemplateNameAt.h,
                kTemplateName, s.lines[size_t(s.chosen)], kLeftMiddle));
    text(GetWidget(kLobbyRmgComputersLabel), kTeamsLabel, lw.Screens().General(kTextTeamsCaption), 0);
    const Widget* under = GetWidget(kLobbyRmgComputersFirst);
    TextButton* teams = Own(std::make_unique<TextButton>(ui, under->x + kTeamsButtonX, under->y + kTeamsButtonY, 0, 0, kTeamsButton, "GSPBUT2.DEF",
                                                         Text("hd.lobby.teams", "{Setup...}").c_str(), kSmall, 0, 1, false, 0,
                                                         kButtonStyle, 1));
    if (teams->icon) teams->width = int16_t(teams->icon->width), teams->height = int16_t(teams->icon->height);
    add(teams);
    text(GetWidget(kLobbyRmgComputerTeamsLabel), kRoadsLabel, Text("hd.lobby.roads", "Road Type"), 1);
    const Widget* row = GetWidget(kLobbyRmgComputerTeamsFirst);
    constexpr int kTickX[] = {2, 0x69, 0xd0}, kPictureX = 0x26, kRoadFrame = 0xd;
    const char* const kRoads[] = {"dirtrd.def", "gravrd.def", "cobbrd.def"};
    for (int i = 0; i < rmg::kRoadKinds; ++i) add(AddIcon(*this, row->x + kTickX[i], row->y + kTickY, kRoadTick0 + i, "ChkBlue.def", s.roads[size_t(i)]));
    for (int i = 0; i < rmg::kRoadKinds; ++i) add(AddIcon(*this, row->x + kTickX[i] + kPictureX, row->y, kRoadPicture0 + i, kRoads[i], kRoadFrame));
    for (Widget* w : added) {
        AddWidget(w, -1);
        SetShown(w, false);
    }
    // The computers' row takes the place of the teams', which goes off the screen with the computers' teams.
    constexpr int kInRow = kLobbyRmgComputersLabel - kLobbyRmgTeamsLabel;
    for (int id = kLobbyRmgComputersLabel; id <= kLobbyRmgComputersRandom; ++id) {
        const Widget* from = GetWidget(id - kInRow);
        Widget* to = GetWidget(id);
        if (from && to) to->x = from->x, to->y = from->y;
    }
    const auto away = [&](int firstId, int lastId) {
        for (int id = firstId; id <= lastId; ++id)
            if (Widget* w = GetWidget(id)) w->x = int16_t(Layout().w), w->y = int16_t(Layout().h), w->width = w->height = 0;
    };
    away(kLobbyRmgTeamsLabel, kLobbyRmgTeamsRandom);
    away(kLobbyRmgComputerTeamsLabel, kLobbyRmgComputerTeamsRandom);
    if (lobby.remoteOn && !IsHost())
        for (int id = kLobbyRmgSizeLabel; id <= kLobbyRmgShowMaps; ++id)
            if (Widget* w = GetWidget(id)) w->Enable(false);
    if (IsHost()) FitHdOptions(false);
    mod::NoteChange("HD.UI.Ext.ScenarioMgr: the random map's page");
}

void LobbyWindow::ShowHdSetup(bool on) {
    if (!HdSetupOn()) return;
    for (int id = kTemplateBack; id <= kLastHdWidget; ++id) SetShown(GetWidget(id), on);
}

// A click on the original's button, made by HD.
void LobbyWindow::HdClick(int id) {
    Message m;
    m.id = kMsgWidget;
    m.codeX = kEvDeselect;
    m.codeY = id;
    m.window = this;
    WindowHandler(m);
}

// 0x010c2a90: the players, the size and the levels brought into the template's limits.
void LobbyWindow::FitHdOptions(bool otherTemplate) {
    const HdTemplateInfo info = lobby.hdSetup.info;  // the clicks may read it again
    auto& o = randomMapOptions;
    const int players = std::max(info.players, kTwoPlayers);
    const HdMapSide least = HdSideOf(info.minSize), most = HdSideOf(info.maxSize);
    const auto sizeButton = [](int side) { return side / kSmallMap + kLobbyRmgSizeLabel; };
    if (info.maxSize < info.minSize) {
        if (o[kOptWater] == kIslands) {
            HdClick(kLobbyRmgWaterFirst);
            return;
        }
    } else {
        if (otherTemplate) {
            if (o[kOptHumans] != -1 && players < o[kOptHumans]) HdClick(kLobbyRmgPlayersLabel + players);
            if (o[kOptComputers] != -1 && players - o[kOptHumans] < o[kOptComputers]) HdClick(kLobbyRmgComputersFirst + players - o[kOptHumans]);
        }
        const int size = HdSizeOf(o[kOptSize], o[kOptLevels] > 1);
        if (size < info.minSize) {
            if (o[kOptSize] < least.side) HdClick(sizeButton(least.side));
            if (o[kOptLevels] - 1 < least.underground) HdClick(kLobbyRmgTwoLevels);
        }
        if (info.maxSize < size) {
            if (most.side < o[kOptSize]) HdClick(sizeButton(most.side));
            if (most.underground < o[kOptLevels] - 1) HdClick(kLobbyRmgTwoLevels);
        }
    }
    GetWidget(kLobbyBegin)->Enable(info.minSize <= info.maxSize);
    DrawWindow(true, kLobbyBegin, kLobbyBegin);
}

// 0x010c2ed0.
void LobbyWindow::RedrawHdSetup() {
    UpdateAllyEnemyFlags(true);
    DrawWindow(false, kAllWidgetsLow, kAllWidgetsHigh);
    Update();
}

// 0x010c2fa0 before updateAllyEnemyFlags: a random map's header has the window's teams.
void LobbyWindow::PutHdTeams() {
    if (!HdSetupOn() || !randomMapSelected) return;
    constexpr uint8_t kTeamsWritten = 7;
    for (size_t i = 0; i < lobby.hdSetup.teams.size(); ++i) {
        const uint8_t team = uint8_t(lobby.hdSetup.teams[i]);
        lw.Game().map.header.SetU8(hdr::kTeams + i, team);
        localHeader.header.SetU8(hdr::kTeams + i, team);
    }
    localHeader.header.SetU8(hdr::kNumTeams, kTeamsWritten);
}

void LobbyWindow::ShowHdTemplateName() {
    const HdScenarioSetup& s = lobby.hdSetup;
    GetWidget(kTemplateBorder)->Draw();
    auto* name = static_cast<TextWidget*>(GetWidget(kTemplateName));
    name->SetText(s.lines[size_t(s.chosen)].c_str());
    name->Draw();
    ui.wm->UpdateScreen(x + name->x, y + name->y, name->width, name->height);
}

// The host's side of message 0x3f6 (0x010bfe80), after the original's.
void LobbyWindow::AfterHdPlayerDropped() {
    ReadHdTemplateInfo();
    SendHdTemplate();
    FitHdOptions(false);
}

// The guest's page shows the host's template and roads; its own choices are not used in this game.
void LobbyWindow::ShowHdHostTemplate(const std::string& line) {
    auto* name = static_cast<TextWidget*>(GetWidget(kTemplateName));
    if (!name) return;
    name->SetText(line.c_str());
    if (inFilterOptions) DrawWindow(true, kTemplateBorder, kTemplateName);
}

void LobbyWindow::ShowHdRoads() {
    const rmg::RoadTicks& roads = lobby.hdSetup.roads;
    for (size_t i = 0; i < roads.size(); ++i)
        if (auto* tick = static_cast<IconWidget*>(GetWidget(kRoadTick0 + int(i)))) tick->frame = roads[i];
    if (inFilterOptions) DrawWindow(true, kRoadTick0, kRoadTick0 + int(roads.size()) - 1);
}

bool LobbyWindow::RunHdSeatChoice(int seat, int mouseY) {  // 0x010b90e0
    constexpr int kFromWindow = 0x30, kAboveMouse = 0x36, kBelowMouse = 0xa7, kFromBottom = 0xdd;
    const int at = mouseY + (fullScreen ? 0 : Layout().centerY);
    int boxY = at - kAboveMouse;
    if (Layout().h < at + kBelowMouse) boxY = Layout().h - kFromBottom;
    Click(ui);
    const LobbyPlayer& p = PlayerOrComputer(seat);
    if (lobby.remoteOn && (p.playerPos == -1 ? !IsHost() : p.dpid != lobby.thisDpid)) return false;
    const map::MapHeader& h = lw.Game().map.header;
    std::vector<int> towns;
    for (int t = 0; t < game::kTownTypeCount; ++t)
        if (h.U16(hdr::kSlots + hdr::kSlotSize * size_t(seat) + hdr::kLegalAlignments) >> t & 1) towns.push_back(t);
    const bool heroes = p.playerPos != -1 && HasRandomHero(seat);
    if (towns.size() <= 1 && !(heroes && p.availableHeroesCount)) return false;
    SeatChoice choice(*this, seat, std::move(towns), heroes, SurfaceX(*this) + kFromWindow, boxY);
    UnderSeatChoice(choice).DoModal(false);
    mod::NoteChange("HD.UI.Ext.ScenarioMgr: a seat's town and hero");
    return true;
}

// 0x010c3110. true: the message is taken.
bool LobbyWindow::HdSetupMessage(Message& msg) {
    if (!HdSetupOn() || msg.id != kMsgWidget) return false;
    HdScenarioSetup& s = lobby.hdSetup;
    const int id = msg.codeY;
    const auto in = [id](int first, int last) { return id >= first && id <= last; };
    if (msg.codeX == kEvSelect) {
        if (id == kTemplateBorder || id == kTemplateName) {
            if (!IsHost()) return false;
            Click(ui);
            const Widget* at = GetWidget(kTemplateBorder);
            TemplateList(lw.Screens(), s, SurfaceX(*this) + at->x, SurfaceY(*this) + at->y + at->height).DoModal(false);
            ShowHdTemplateName();
            ReadHdTemplateInfo();
            SendHdTemplate();
            FitHdOptions(true);
            mod::NoteChange("HD.UI.Ext.ScenarioMgr: the template");
            return true;
        }
        if (in(kRoadTick0, kRoadTick0 + rmg::kRoadKinds - 1)) {
            auto* tick = static_cast<IconWidget*>(GetWidget(id));
            tick->frame = tick->frame == 0;
            s.roads[size_t(id - kRoadTick0)] = tick->frame != 0;
            tick->Draw();
            ui.wm->UpdateScreen(x + tick->x, y + tick->y, tick->width, tick->height);
            Click(ui);
            SendHdRoads();
        }
        return false;
    }
    if (msg.codeX != kEvDeselect) return false;
    const bool town = in(kLobbyTownDetailFirst, kLobbyTownDetailLast), hero = in(kLobbyHeroDetailFirst, kLobbyHeroDetailLast);
    if (town || hero) {
        if (RunHdSeatChoice(id - (town ? kLobbyTownDetailFirst : kLobbyHeroDetailFirst), msg.mouseY))
            for (int i = 0; i < game::kPlayerCount; ++i)
                if (int8_t(lobby.setup[setup::kPlayerPos + size_t(i)]) >= 0) DrawHeroAdvancedOption(i, true, -1);
        return true;
    }
    if (in(kLobbyRmgWaterFirst, kLobbyRmgWaterRandom)) {
        const bool islands = randomMapOptions[kOptWater] == kIslands;
        OwnWindowHandler(msg);
        if (islands != (randomMapOptions[kOptWater] == kIslands)) {
            MakeHdTemplateLines();
            ShowHdTemplateName();
            SendHdTemplate();
            FitHdOptions(false);
        }
        return true;
    }
    if (in(kLobbyScenarioOptions, kLobbyRandomMapOptions) || id == kLobbyRmgShowMaps) {
        OwnWindowHandler(msg);
        RedrawHdSetup();
        SendHdTeams();
        return true;
    }
    if (id == kTeamsButton) {
        std::vector<int> seats;
        for (int i = 0; i < game::kPlayerCount; ++i)
            if (int8_t(lobby.setup[setup::kPlayerPos + size_t(i)]) >= 0) seats.push_back(i);
        TeamsWindow(lw.Screens(), s.teams, std::move(seats)).DoModal(false);
        RedrawHdSetup();
        SendHdTeams();
        mod::NoteChange("HD.UI.Ext.ScenarioMgr: the teams");
        return true;
    }
    if (in(kLobbyRmgSizeSmall, kLobbyRmgTwoLevels) || in(kLobbyRmgPlayersFirst, kLobbyRmgPlayersFirst + game::kPlayerCount - 1) ||
        in(kLobbyRmgComputersFirst, kLobbyRmgComputersFirst + game::kPlayerCount - 1)) {
        OwnWindowHandler(msg);
        FitHdOptions(false);
        return true;
    }
    return false;
}

// 0x010b8920 and the choice window's: on a random map the larger window, else the original's.
void LobbyWindow::ShowHdHeroPopup(int heroId) {
    screens::ScreenWorld& sw = lw.Screens();
    if (HdSetupOn() && randomMapSelected) {
        HeroInfoWindow w(sw, heroId);
        ui.wm->DoQuickView(&w);
        mod::NoteChange("HD.UI.Ext.ScenarioMgr: the information about a hero");
        return;
    }
    const game::HeroState& hero = sw.game->heroes[size_t(heroId)];
    const char* specialty = screens::SpecialtyShortText(sw, hero);
    res::Pcx8Resource* picture = ui.GetBitmap816(sw.Portrait(hero.picture, false));
    HeroDlg dlg(ui, !saveMode && !loadMode);
    if (!dlg.CreateWin(picture, hero.name, heroSpecificAbility, heroId, specialty ? specialty : "",
                       screens::HeroClassName(sw, hero).c_str(), sw.General(kTextHeroCaption), sw.General(kTextSpecialtyCaption)))
        sw.Refuse(__LINE__);
    else
        dlg.DoModal(false);
    if (picture) ui.Dispose(picture);
}

// ---- HD+'s starting heroes (wzx_HW) ----

bool LobbyWindow::HdChoosesSeats() {
    return mod::Current().hd.computerHeroes && IsHost() && randomMapSelected && !loadMode && !saveMode;
}

// 0x100052d0: another seat, a computer's too, has the same town and the hero of this place in the list.
bool LobbyWindow::HdFaceTaken(int index, const LobbyPlayer& player) {
    for (int i = 0; i < game::kPlayerCount; ++i) {
        const LobbyPlayer& p = PlayerOrComputer(i);
        if (&p != &player && p.townIndex == player.townIndex && p.heroIndex != -1 && p.heroIndex == index) return true;
    }
    return false;
}

// 0x10005150 instead of checkFaces: the later one of two same choices takes the next hero.
void LobbyWindow::CheckHdFaces() {
    for (int i = 0; i < game::kPlayerCount; ++i) {
        LobbyPlayer& player = PlayerOrComputer(i);
        if (player.heroIndex == -1) continue;
        for (int j = game::kPlayerCount - 1; j >= 0; --j) {
            const LobbyPlayer& p = PlayerOrComputer(j);
            if (&p != &player && p.townIndex == player.townIndex && p.heroIndex != -1 && p.heroIndex == player.heroIndex)
                GetHeroFace(1, player);
        }
    }
}

void LobbyWindow::KeepHdSeats() {
    if (!HdChoosesSeats()) return;
    for (size_t i = 0; i < computerPlayers.size(); ++i) {
        const LobbyPlayer& p = computerPlayers[i];
        lobby.hdSeats.seats[i] = {p.townIndex, p.heroIndex, p.startBonusIndex};
    }
    lobby.hdSeats.kept = true;
}

void LobbyWindow::RestoreHdSeats() {
    if (!lobby.hdSeats.kept || !HdChoosesSeats()) return;
    for (size_t i = 0; i < computerPlayers.size(); ++i) {
        const HdSeatChoices::Seat& s = lobby.hdSeats.seats[i];
        computerPlayers[i].townIndex = s.town, computerPlayers[i].heroIndex = s.hero, computerPlayers[i].startBonusIndex = s.bonus;
    }
    mod::NoteChange("HD+: the computers' towns and heroes kept");
}

// 0x010bccf0.
HdRandomMapNames LobbyWindow::HdNames() {
    std::vector<std::string> players;
    if (IsMultiPlayer()) {
        for (const LobbyPlayer& p : humanPlayers)
            if (p.dpid) players.push_back(HandlerName(p));
    } else {
        players.push_back(lobby.networkDefaultName);
    }
    const HdScenarioSetup& s = lobby.hdSetup;
    mod::NoteChange("HD.Misc.RenameRandMap");
    return NameHdRandomMap(players, lw.host->UtcNow(),
                           s.templates.empty() ? Text("hd.lobby.defaultTemplate", "default") : s.Template());
}

}  // namespace h3::ui::menu

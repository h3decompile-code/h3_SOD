#include "h3/ui/screens/hd_quest_log.h"

#include <algorithm>
#include <cstdio>

#include "h3/adv/pathfinder.h"
#include "h3/content/ids.h"
#include "h3/content/text.h"
#include "h3/game/hero_state.h"
#include "h3/map/h3m_objects.h"
#include "h3/mod/options.h"
#include "h3/mod/sodsp_state.h"
#include "h3/res/loader.h"
#include "h3/ui/advmap/adv_cells.h"
#include "h3/ui/advmap/adv_hover.h"
#include "h3/ui/hd_box.h"
#include "h3/ui/layout.h"

namespace h3::ui::screens {

namespace {
HdQuestLogWindow* g_window = nullptr;  // the scroll bar's function has no other way to it

// The window: as wide as the widest quest's pictures need, as high as its rows.
constexpr int kExtraW = 0x15a, kBaseH = 0x200, kBaseRows = 4, kTallRows = 5, kRowGrowth = 0x5c, kRaise = 0x10;
constexpr int kTallMinH = 0x298;  // from this screen on, five rows
constexpr int kTitleH = 0x40, kTitleFontAlign = 5;
constexpr int kHelpTitleRow = 0x127;  // Help.txt: the quest log's title
// A row.
constexpr int kRowY = 0x36, kRowH = 0x5a;
constexpr int kIconX = 0x1d, kTextX = 0x6d, kTextW = 0x70, kTitleTextH = 0x52, kDaysY = 0x2c, kDaysH = 0x2e;
constexpr int kFrameX = 0x1e, kFrameY = 6, kFrameExtraW = 0x110, kFrameH = 0x5c;
constexpr int kPayloadX = 0x10d;  // where the pictures of what is asked begin
constexpr int kBoxStep = 0x36, kPortraitStep = 0x3e, kInBox = 2;
constexpr int kNumberH = 0x12, kNumberInPicture = 0x12;
constexpr int kBoxBottom = 0x4a;  // an artifact box with its number under it
constexpr int kMarkX = 0xfb;      // the check mark over a portrait's corner (with the portrait's width)
constexpr int kResourceX = 0x11a, kResourceY = 0x21, kResourceNumberY = 0x48;
constexpr int kSkills = 4, kArtifacts = 8, kCreatures = game::kArmySlotCount, kResources = game::kResourceCount;
constexpr int kExperienceFrame = 4, kKnowledgeFrame = 5;  // PSKIL42.def
constexpr int kCreatureFrame0 = 2;                        // TwCrPort.def
// The lower edge.
constexpr int kSliderRight = 0x2e, kSliderY = 0x3c, kSliderW = 0x10, kSliderExtraH = 2, kSliderPage = 0x12, kSliderMin = 4;
constexpr int kCloseRight = 0x5e, kCloseGap = 0xc;
constexpr int kStatusX = 8, kStatusRise = 0x1a, kStatusH = 0x12;
constexpr int kPicture = 0x800, kAcceptStyle = 2, kKeyEscapeCode = 1;
constexpr int kShown = kStActive | kStDrawn;
constexpr int kTextSeerHut = 0x15c;      // genrltxt.txt: the hut's name with its seer's
constexpr int kNameQuestGuard = 0xd7;    // objnames.txt
constexpr int kObjectSeerHut = 0x53, kObjectQuestGuard = 0xd7;

enum QuestKind {
    kLevelQuest = 1, kSkillQuest, kDefeatHero, kDefeatMonster, kArtifactQuest, kCreatureQuest, kResourceQuest, kBeHeroQuest,
    kBePlayerQuest
};

int FrameOfSkill(int skill) { return skill == kSkills - 1 ? kKnowledgeFrame : skill; }

void SliderMoved(int state, Window*) {
    if (g_window) g_window->Scroll(state);
}

// game::numDays as HD counts it: 0 before the first day (a new map's date).
int Today(const map::NewMapGame& g) {
    constexpr uint32_t kFirstDay = 111, kMonthDays = 28, kWeekDays = 7;
    const uint32_t date = uint32_t(g.date.month) * 100 + uint32_t(g.date.week) * 10 + g.date.day;
    if (date < kFirstDay) return 0;
    return int((date / 100 - 1) * kMonthDays + (date % 100 / 10 - 1) * kWeekDays + date % 10);
}

uint32_t Packed(uint32_t x, uint32_t y, uint32_t z) {
    return (y & adv::kPointCoordBits) << adv::kPointYShift | (x & adv::kPointCoordBits) |
           (z & adv::kPointLevelBits) << adv::kPointZShift;
}

// The view's origin with (x, y) in the middle.
uint32_t OriginOf(uint32_t x, uint32_t y, uint32_t z) {
    return Packed(x - uint32_t(Layout().viewCX), y - uint32_t(Layout().viewCY), z);
}

int SignedCoord(uint32_t field) {  // a type_point's 10-bit coordinate
    constexpr int kUnused = 6;
    return int(int16_t(uint16_t(field << kUnused))) >> kUnused;
}

std::string Number(int v) {
    char buf[16];
    std::snprintf(buf, sizeof buf, "%d", v);
    return buf;
}

// How wide the pictures of what the quest asks for are.
int PayloadWidth(const map::Quest& q) {
    switch (q.type) {
    case kLevelQuest: return kBoxStep;
    case kSkillQuest: return kBoxStep * int(std::count_if(q.primary.begin(), q.primary.end(), [](uint8_t v) { return v != 0; }));
    case kDefeatHero:
    case kDefeatMonster:
    case kBeHeroQuest:
    case kBePlayerQuest: return kPortraitStep;
    case kArtifactQuest: return kBoxStep * int(q.artifacts.size());
    case kCreatureQuest: return kPortraitStep * int(q.creatureCounts.size());
    case kResourceQuest:
        return kPortraitStep * int(std::count_if(q.resources.begin(), q.resources.end(), [](int32_t v) { return v != 0; }));
    default: return 0;
    }
}

int WindowWidth(const ScreenWorld& w, const std::vector<HdQuestEntry>& entries) {
    int widest = kBoxStep;
    for (const HdQuestEntry& e : entries) widest = std::max(widest, PayloadWidth(w.game->map.map.objects.quests[size_t(e.quest)]));
    return widest + kExtraW;
}

int RowCount(const ScreenLayout& screen = Layout()) { return screen.h < kTallMinH ? kBaseRows : kTallRows; }
int WindowHeight(const ScreenLayout& screen = Layout()) { return kBaseH + (RowCount(screen) - kBaseRows) * kRowGrowth; }

// The sprite's own size, as HD gives it to a widget made without one.
void TakeSpriteSize(IconWidget& w) {
    if (!w.sprite) return;
    w.width = int16_t(w.sprite->width);
    w.height = int16_t(w.sprite->height);
}
}  // namespace

std::vector<HdQuestEntry> HdQuestEntries(ScreenWorld& w, const QuestLogWorld& log) {
    std::vector<HdQuestEntry> entries;
    const map::NewMapGame& g = *w.game;
    const map::MapBody& body = g.map.map.body;
    const map::MapObjects& o = g.map.map.objects;
    advmap::AdvMapWorld cells;
    cells.game = w.game;
    map::ObjectReadContext bounds;
    bounds.mapWidth = bounds.mapHeight = body.size;
    const int today = Today(g);
    for (const map::MapObject& object : o.objects) {
        const map::ObjectTemplate* t = map::ObjectTypeOf(o, object);
        int32_t x = -1, y = -1;
        if (!t || body.size <= 0 || !map::FindTrigger(object, *t, bounds, x, y)) {
            w.Refuse(__LINE__);
            continue;
        }
        // Without an entrance (-1): the last cell of the map, as an unsigned coordinate.
        const uint32_t last = uint32_t(body.size) - 1;
        const uint32_t cx = std::min(uint32_t(x), last), cy = std::min(uint32_t(y), last);
        const uint32_t level = std::min<uint32_t>(object.z, body.underground);
        const size_t at = (size_t(level) * size_t(body.size) + cy) * size_t(body.size) + cx;
        int32_t type = 0;
        uint32_t index = 0;
        if (at >= body.cells.size() || !advmap::CellMapObject(cells, body.cells[at], type) ||
            !advmap::CellMapExtraInfo(cells, body.cells[at], index)) {
            w.Refuse(__LINE__);
            continue;
        }
        HdQuestEntry e;
        decltype(map::SeerHut::visited) visited{};
        if (type == kObjectSeerHut) {
            if (index >= o.seerHuts.size()) {
                w.Refuse(__LINE__);
                continue;
            }
            const map::SeerHut& hut = o.seerHuts[index];
            visited = hut.visited, e.quest = hut.quest;
        } else if (type == kObjectQuestGuard) {
            if (index >= o.questGuards.size()) {
                w.Refuse(__LINE__);
                continue;
            }
            visited = o.questGuards[index].visited, e.quest = o.questGuards[index].quest;
        } else {
            continue;
        }
        if (!(visited & (1u << (uint32_t(w.localPlayer) & 31))) || e.quest < 0) continue;
        if (size_t(e.quest) >= o.quests.size()) {
            w.Refuse(__LINE__);
            continue;
        }
        const map::Quest& q = o.quests[size_t(e.quest)];
        if (q.deadline >= 0 && q.deadline < today) continue;
        if (type == kObjectSeerHut) {
            const std::optional<std::string> name =
                log.seerNames ? advmap::SeerName(o.seerHuts[index], *log.seerNames) : std::nullopt;
            const std::optional<std::string> title =
                name ? map::FormatText(w.General(kTextSeerHut), {*name}) : std::nullopt;
            if (!title) w.Refuse(__LINE__);
            e.title = title.value_or("");
        } else {
            e.title = TextLine(w.db->texts, game::TextFileId::AdvObjNames, kNameQuestGuard);
        }
        const size_t templateIndex = object.templateIndex;
        const res::Def* def = templateIndex < o.templateDefs.size() ? o.templateDefs[templateIndex] : nullptr;
        e.icon = def ? def->Name() : t->defName;
        e.origin = OriginOf(uint32_t(x), uint32_t(y), object.z);
        entries.push_back(std::move(e));
    }
    return entries;
}

HdQuestLogWindow::HdQuestLogWindow(ScreenWorld& w, const QuestLogWorld& log, std::vector<HdQuestEntry> list)
    : AdvPopup(w, (Layout().w - WindowWidth(w, list)) / 2, (Layout().h - WindowHeight()) / 2 - kRaise, WindowWidth(w, list),
               WindowHeight(), kWinSaveBackground | kWinShadowed),
      entries(std::move(list)), rows(RowCount()), log_(log) {
    exitCommand = 0;  // HD's vtable 0x011149e0 (hd_adv_menu.cpp)
    g_window = this;
    fullScreen = true;  // five rows are higher than the 800x600 canvas
    if (const ScreenLayout& there = RulesLayout(); &there != &Layout())
        played = {(there.w - width) / 2, (there.h - WindowHeight(there)) / 2 - kRaise, WindowHeight(there),
                  kSliderY + RowCount(there) * kRowH};
    Own(std::make_unique<HdBox>(ui, 0, 0, width, height, 0, world.localPlayer, true));
    const auto* help = world.db->texts.Table(game::TextTableId::Help).res;
    const char* title = help && help->table.Rows() > kHelpTitleRow ? help->table.Cell(kHelpTitleRow, 0) : "";
    Own(std::make_unique<TextWidget>(ui, 0, 0, width, kTitleH, title, "bigfont.fnt", kColorPrimary, 0, kTitleFontAlign, 0, 0));
    for (int row = 0; row < rows; ++row) MakeRow(row);
    const int count = std::max(int(entries.size()) - rows + 1, 0);
    Slider* slider = Own(std::make_unique<Slider>(ui, width - kSliderRight, kSliderY, kSliderW, rows * kRowH + kSliderExtraH,
                                                  kSlider, count, &SliderMoved, Slider::kBrown, kSliderPage, false));
    slider_ = slider;
    const int closeX = width - kCloseRight, closeY = slider->y + slider->height + kCloseGap;
    BitmapBorder* box = Own(std::make_unique<BitmapBorder>(ui, closeX, closeY - 1, 0, 0, 0, "box64x32.pcx", kPicture));
    if (box->image) box->width = int16_t(box->image->pcx.width), box->height = int16_t(box->image->pcx.height);
    Button* close = Own(std::make_unique<Button>(ui, closeX + 1, closeY, 0, 0, kClose, "ICN6432.def", 0, 1, false,
                                                 kKeyEscapeCode, kAcceptStyle));
    if (close->icon) close->width = int16_t(close->icon->width), close->height = int16_t(close->icon->height);
    status_ = Own(std::make_unique<BitmapBackedTextWidget>(ui, kStatusX, height - kStatusRise, width - 2 * kStatusX, kStatusH, "",
                                                           "smalfont.fnt", "HD_TStat.pcx", kColorPrimary, kStatus,
                                                           kTitleFontAlign, 0));
    for (Widget* wd : widgets) AddWidget(wd, -1);
    slider->Enable(int(entries.size()) > kSliderMin);
    HideRows();
    ShowRows();
}

HdQuestLogWindow::~HdQuestLogWindow() {
    if (g_window == this) g_window = nullptr;
}

const map::Quest& HdQuestLogWindow::QuestOf(int entry) const {
    return world.game->map.map.objects.quests[size_t(entries[size_t(entry)].quest)];
}

// The row's widgets in their drawing order: HD moves the hut's picture and the monster's to the end of the list, over
// the row's frame.
void HdQuestLogWindow::MakeRow(int row) {
    const int base = (row + 1) * kRowIds, topY = kRowY + row * kRowH, bottom = topY + kRowH;
    auto text = [&](int x, int y, int w, int h, int id, uint32_t justify, const char* font = "smalfont.fnt") {
        Own(std::make_unique<TextWidget>(ui, x, y, w, h, "", font, kColorPrimary, base + id, justify, 0, 0));
    };
    auto icon = [&](int x, int y, int id, const char* def, int frame) {
        IconWidget* i = Own(std::make_unique<IconWidget>(ui, x, y, 0, 0, base + id, def, frame, 0, false, 0, IconWidget::kPlain));
        TakeSpriteSize(*i);
        return i;
    };
    auto picture = [&](int x, int id, const char* name, int bottomY) {
        BitmapBorder* b = Own(std::make_unique<BitmapBorder>(ui, x, topY, 0, 0, base + id, name, kPicture));
        if (b->image) b->width = int16_t(b->image->pcx.width), b->height = int16_t(b->image->pcx.height);
        b->y = int16_t(bottomY - b->height);
        return b;
    };
    auto mark = [&](const Widget& over, int id) {
        icon(over.width + kMarkX, over.y + over.height - kNumberInPicture, id, "tpthchk.def", 1);
    };
    constexpr uint32_t kCentred = 5, kBottomCentred = 6, kUnderIcon = 8;
    text(kTextX, topY, kTextW, kTitleTextH, kTitle, kUnderIcon);
    text(kTextX, topY + kDaysY, kTextW, kDaysH, kDays, 0);
    const char* const kBox = "artslot.pcx";
    BitmapBorder* box = picture(kPayloadX, kLevelBox, kBox, topY + kBoxBottom);
    text(kPayloadX, box->y + box->height - 1, box->width, kNumberH, kLevel, kCentred);
    icon(kPayloadX + kInBox, box->y + kInBox, kLevelPicture, "PSKIL42.def", kExperienceFrame);
    for (int i = 0; i < kSkills; ++i) {
        const int x = kPayloadX + i * kBoxStep;
        box = picture(x, kSkillBox + i, kBox, topY + kBoxBottom);
        text(x, box->y + box->height - 1, box->width, kNumberH, kSkill + i, kCentred);
        icon(x + kInBox, box->y + kInBox, kSkillPicture + i, "PSKIL42.def", FrameOfSkill(i));
    }
    const char* const anyone = world.Portrait(0, true);
    mark(*picture(kPayloadX, kHero, anyone, bottom), kHeroMark);
    // The boxes and the artifacts in them.
    for (int i = 0; i < kArtifacts; ++i) {
        const int x = kPayloadX + i * kBoxStep;
        picture(x, kArtifactBox + i, kBox, bottom);
        IconWidget* a = icon(x + kInBox, topY, kArtifact + i, "Artifact.def", 0);
        a->y = int16_t(bottom - kInBox - a->height);
    }
    for (int i = 0; i < kCreatures; ++i) {
        const int x = kPayloadX + i * kPortraitStep;
        IconWidget* c = icon(x, topY, kCreature + i, "TwCrPort.def", 0);
        c->y = int16_t(bottom - c->height);
        text(x, c->y + c->height - kNumberInPicture, c->width, kNumberH, kCreatureCount + i, kBottomCentred, "verd10b.fnt");
    }
    for (int i = 0; i < kResources; ++i) {
        icon(kResourceX + i * kPortraitStep, topY + kResourceY, kResource + i, "RESOURCE.def", i);
        text(kPayloadX + i * kPortraitStep, topY + kResourceNumberY, kPortraitStep, kNumberH, kResourceCount + i, kCentred);
    }
    picture(kPayloadX, kBeHero, anyone, bottom);
    IconWidget* player = icon(kPayloadX, topY, kPlayer, "CREST58.def", 0);
    player->y = int16_t(bottom - player->height);
    Own(std::make_unique<BitmapBorder>(ui, kFrameX, topY + kFrameY, width - kExtraW + kFrameExtraW, kFrameH, base + kFrame,
                                       "QuesLoFr.pcx", kPicture));
    IconWidget* object = icon(kIconX, topY, kIcon, "AVXseer0.def", 0);
    object->y = int16_t(bottom - object->height);
    IconWidget* monster = icon(kPayloadX, topY, kMonster, "TwCrPort.def", 0);
    monster->y = int16_t(bottom - monster->height);
    mark(*monster, kMonsterMark);
}

void HdQuestLogWindow::HideRows() {
    for (int row = 0; row < rows; ++row) {
        const int base = (row + 1) * kRowIds;
        for (Widget* w : widgets)
            if (w->id >= base && w->id < base + kRowIds && w->id != base + kFrame) w->SendMessage(kCmdClearStatus, kShown);
    }
}

Widget* HdQuestLogWindow::Shown(int id) {
    Widget* w = GetWidget(id);
    if (!w) {
        world.Refuse(__LINE__);  // more artifacts or creatures than HD has widgets for: it faults
        return nullptr;
    }
    w->SendMessage(kCmdSetStatus, kShown);
    return w;
}

void HdQuestLogWindow::ShowText(int id, const std::string& text) {
    if (Widget* w = Shown(id)) static_cast<TextWidget*>(w)->SetText(text.c_str());
}

void HdQuestLogWindow::ShowIcon(int id, int frame) {
    if (Widget* w = Shown(id)) static_cast<IconWidget*>(w)->frame = frame;
}

void HdQuestLogWindow::ShowPortrait(int id, int64_t hero) {
    if (hero < 0 || uint64_t(hero) >= world.game->heroes.size()) return world.Refuse(__LINE__);
    if (Widget* w = Shown(id))
        static_cast<BitmapBorder*>(w)->SetImage(world.Portrait(uint8_t(world.game->heroes[size_t(hero)].picture), true));
}

void HdQuestLogWindow::ShowRows() {
    for (int row = 0; row < rows && top + row < int(entries.size()); ++row) ShowRow(row);
}

void HdQuestLogWindow::ShowRow(int row) {
    const int base = (row + 1) * kRowIds;
    const HdQuestEntry& e = entries[size_t(top + row)];
    const map::Quest& q = QuestOf(top + row);
    if (IconWidget* object = static_cast<IconWidget*>(Shown(base + kIcon))) {
        object->SetSprite(e.icon.c_str());
        TakeSpriteSize(*object);
        object->x = kIconX;
        object->y = int16_t(kRowY + (row + 1) * kRowH - object->height);
    }
    ShowText(base + kTitle, e.title);
    ShowText(base + kDays, q.deadline < 0 ? std::string()
                                          : content::CoreGameText("hd.questLog.days",
                                                                  {{"days", std::to_string(q.deadline - Today(*world.game))}}));
    int shown = 0;
    switch (q.type) {
    case kLevelQuest:
        Shown(base + kLevelBox);
        ShowText(base + kLevel, Number(int(q.value)));
        Shown(base + kLevelPicture);
        break;
    case kSkillQuest:
        for (int i = 0; i < kSkills; ++i) {
            if (!q.primary[size_t(i)]) continue;
            Shown(base + kSkillBox + shown);
            ShowText(base + kSkill + shown, Number(q.primary[size_t(i)]));
            ShowIcon(base + kSkillPicture + shown, FrameOfSkill(i));
            ++shown;
        }
        break;
    case kDefeatHero:
        ShowPortrait(base + kHero, int32_t(q.target));
        Shown(base + kHeroMark);
        break;
    case kDefeatMonster:
        ShowIcon(base + kMonster, q.monster + kCreatureFrame0);
        Shown(base + kMonsterMark);
        break;
    case kArtifactQuest:
        for (size_t i = 0; i < q.artifacts.size(); ++i) {
            Shown(base + kArtifactBox + int(i));
            ShowIcon(base + kArtifact + int(i), q.artifacts[i]);
        }
        break;
    case kCreatureQuest:
        for (size_t i = 0; i < q.creatureCounts.size() && i < q.creatureTypes.size(); ++i) {
            ShowIcon(base + kCreature + int(i), q.creatureTypes[i] + kCreatureFrame0);
            ShowText(base + kCreatureCount + int(i), Number(q.creatureCounts[i]));
        }
        break;
    case kResourceQuest:
        for (int i = 0; i < kResources; ++i) {
            if (!q.resources[size_t(i)]) continue;
            ShowIcon(base + kResource + shown, i);
            ShowText(base + kResourceCount + shown, Number(q.resources[size_t(i)]));
            ++shown;
        }
        break;
    case kBeHeroQuest: ShowPortrait(base + kBeHero, int32_t(q.value)); break;
    case kBePlayerQuest: ShowIcon(base + kPlayer, int(q.value)); break;
    default: break;
    }
}

void HdQuestLogWindow::Scroll(int first) {
    top = first;
    HideRows();
    ShowRows();
    DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
}

// The status line of the widget under the pointer: where a click leads, or the quest's own description.
std::string HdQuestLogWindow::StatusText(int mouseX, int mouseY) const {
    const Widget* w = FindWidgetPtr(mouseX, mouseY);
    if (!w) return {};
    const int row = w->id / kRowIds - 1, part = w->id % kRowIds, entry = top + row;
    if (row < 0 || row >= rows || entry < 0 || entry >= int(entries.size())) return {};
    const auto lead = [](const std::string& name) { return name + ". " + content::CoreGameText("hd.questLog.show") + "."; };
    const map::Quest& q = QuestOf(entry);
    switch (part) {
    case kIcon: return lead(entries[size_t(entry)].title);
    case kMonster:
    case kMonsterMark:
        if (q.monster < 0 || size_t(q.monster) >= world.db->creatures.size()) {
            world.Refuse(__LINE__);
            return {};
        }
        return lead(world.db->creatures[size_t(q.monster)].namePlural);
    case kFrame: {
        const std::optional<std::string> description = advmap::QuestDescription(q, *log_.quests);
        if (!description) world.Refuse(__LINE__);
        std::string text = description.value_or("");
        constexpr char kEmptyCharacter = 1;  // the font's: in the place of the brackets
        for (char& c : text)
            if (c == '(' || c == ')') c = kEmptyCharacter;
        return text;
    }
    default: return {};
    }
}

int HdQuestLogWindow::Choose(Message& msg, std::optional<uint32_t> origin) {
    chosen_ = origin;
    return ExitDialog(msg);
}

int HdQuestLogWindow::WindowHandler(Message& msg) {
    const int result = AdvPopup::WindowHandler(msg);
    if (msg.id == kMsgMouseMove) {
        status_->SetText(StatusText(msg.mouseX, msg.mouseY).c_str());
        status_->Draw();
        ui.wm->UpdateScreen(x + status_->x, y + status_->y, status_->width, status_->height);
        return kConsume;
    }
    if (msg.id != kMsgWidget || msg.codeX != kEvDeselect) return result;
    const int row = msg.codeY / kRowIds - 1, part = msg.codeY % kRowIds, entry = top + row;
    if (row >= 0 && row < rows && entry < int(entries.size())) {
        if (part == kIcon || part == kTitle || part == kDays) return Choose(msg, entries[size_t(entry)].origin);
        if (part == kMonster || part == kMonsterMark) {
            const uint32_t at = QuestOf(entry).target;  // the monster's own place, whatever it is now
            constexpr int kLevelTop = 14, kLevelUnused = 12;
            const int level = int(int16_t(uint16_t(at >> kLevelTop))) >> kLevelUnused;
            return Choose(msg, OriginOf(uint32_t(SignedCoord(at)), uint32_t(SignedCoord(at >> adv::kPointYShift)),
                                        uint32_t(level)));
        }
    }
    if (msg.codeY == kEnter || msg.codeY == kClose) return Choose(msg, std::nullopt);
    return result;
}

void HdQuestLogWindow::PlaceFrom(const ScreenLayout& was, int& px, int& py) const {
    const int wasX = (was.w - width) / 2, wasY = (was.h - WindowHeight(was)) / 2 - kRaise;
    // What is under the rows stands from the bottom.
    if (py - wasY > slider_->y + RowCount(was) * kRowH) py += height - WindowHeight(was);
    px += x - wasX, py += y - wasY;
}

std::optional<uint32_t> HdQuestLogWindow::Run() {
    DoModal(false);
    return chosen_;
}

bool HdQuestLogOn(const Ui& ui) {
    if (!mod::Current().hd.questLog || mod::SodSpFeature(mod::kFeaturePlainQuestLog)) return false;
    for (const char* picture : {"QuesLoFr.pcx", "artslot.pcx", "HD_TStat.pcx"})  // HD's own files
        if (!res::HasPcx8(*ui.res, picture)) return false;
    return true;
}

std::optional<uint32_t> DoHdQuestLog(ScreenWorld& w, const QuestLogWorld& log, int frame, int set) {
    w.host->SetPointer(0, 0);
    std::optional<uint32_t> origin;
    {
        HdQuestLogWindow window(w, log, HdQuestEntries(w, log));
        origin = window.Run();
    }
    w.host->SetPointer(frame, set);
    return origin;
}

}  // namespace h3::ui::screens

// SoD_SP's Advanced Dialogs of the seer huts and the quest guards (0x10021c10): what is asked, the last day, and a
// seer's reward in a box of its own.
#include <algorithm>

#include "h3/map/quest_texts.h"
#include "h3/ui/hd_box.h"
#include "h3/ui/sprite.h"
#include "h3/ui/screens/sodsp_dialogs_impl.h"

namespace h3::ui::screens::sodsp {

namespace {
enum QuestKind : int32_t {
    kLevel = 1, kPrimary = 2, kDefeatHero = 3, kDefeatMonster = 4, kArtifacts = 5, kCreatures = 6,
    kResources = 7,
    kBeHero = 8, kBePlayer = 9
};
enum RewardKind : int32_t {
    kExperience = 1, kMana = 2, kMorale = 3, kLuck = 4, kResource = 5, kPrimarySkill = 6, kSecondarySkill = 7, kArtifact = 8,
    kSpell = 9, kCreature = 10
};
constexpr const char *kMoralePicture = "imrl42.def", *kLuckPicture = "ilck42.def", *kPlayerCrest = "crest58.def";
constexpr int kLeastWidth = 0xe6, kRewardHeight = 100, kDeadlineHeight = 0x14;
constexpr int kLineHeight = 0x14, kTextX = 0x14;
constexpr int kPortraitHalf = 0x1d, kUnderPortrait = 0x74, kAfterPortrait = 0x86, kAfterSmallRow = 0x5b;
constexpr int kPrimaryHalf = 0x16, kUnderPrimary = 0x5a, kAfterPrimary = 0x68, kCreatureHalf = 0x10, kAfterMonster = 0x6f,
              kAfterArtifacts = 0x5e, kCrestFrame = 0x3c, kAround = 2;
constexpr uint32_t kMonsterBits = 0xfff;

// The first guard column of seerhut.txt: five lines a kind, the fourth names what the quest is about.
constexpr int kLinesOfKind = 5, kNameLine = 3, kTooLateLine = 50;

struct Drawing {
    const Object& o;
    const map::Quest& quest;
    SodSpCanvas& c;

    const std::string& Line(int line) const { return o.world.quests->seerHut->guard[0][size_t(line)]; }
    void Text(const std::string& text, int y, int colour) const {
        c.SmallText(text, kTextX, y, c.Width() - kEdges, kLineHeight, colour, kCentreAcross);
    }
    void Named(int kind, const map::FormatArg& what, int y, int colour) const {
        Text(map::FormatText(Line(kLinesOfKind * kind + kNameLine), {what}).value_or(""), y, colour);
    }
};

int Primaries(const map::Quest& q) { return int(q.primary.size() - std::count(q.primary.begin(), q.primary.end(), uint8_t(0))); }

// What the quest adds to the window's height, and the width of its row.
struct Size {
    int height = 0, width = kLeastWidth;
};
Size SizeOf(const map::Quest& q) {
    constexpr int kPrimaryMore = 0x3e, kPortraitMore = 0x58, kMonsterMore = 0x41, kArtifactsMore = 0x30, kSmallRowMore = 0x2d;
    const auto row = [](size_t count, int step) { return std::max(kLeastWidth, int(count) * step + kEdges); };
    switch (q.type) {
    case kLevel:
    case kPrimary: return {kPrimaryMore};
    case kDefeatHero:
    case kBeHero:
    case kBePlayer: return {kPortraitMore};
    case kDefeatMonster: return {kMonsterMore};
    case kArtifacts: return {kArtifactsMore, row(q.artifacts.size(), kLargeStep)};
    case kCreatures: return {kSmallRowMore, row(q.creatureCounts.size(), kSmallStep)};
    case kResources: return {kSmallRowMore, row(size_t(Filled(q.resources.data())), kSmallStep)};
    default: return {};
    }
}

// Draws what is asked; the next line's place, -1: not reproduced.
int DrawTask(const Drawing& d) {
    const map::Quest& q = d.quest;
    SodSpCanvas& c = d.c;
    const int width = c.Width(), middle = width / 2;
    const auto hero = [&](int32_t index, int colour) {
        const std::vector<game::HeroState>& heroes = d.o.Game().heroes;
        if (index == -1) return kFirstRow;
        if (index < 0 || size_t(index) >= heroes.size()) return -1;
        c.Portrait(middle - kPortraitHalf, index, true);
        d.Named(q.type, game::HeroNameText(heroes[size_t(index)]), kUnderPortrait, colour);
        return kAfterPortrait;
    };
    switch (q.type) {
    case kLevel:
        c.PrimarySkill(middle - kPrimaryHalf, kFirstRow, kExperienceFrame, 0, false);
        d.Named(kLevel, int32_t(q.value), kUnderPrimary, kColorPrimary);
        return kAfterPrimary;
    case kPrimary: {
        int x = (width - Primaries(q) * kLargeStep) >> 1;
        for (int i = 0; i < int(q.primary.size()); ++i) {
            if (!q.primary[size_t(i)]) continue;
            c.PrimarySkill(x, kFirstRow, PrimaryFrame(i), int8_t(q.primary[size_t(i)]));
            x += kLargeStep;
        }
        return kAfterPrimary;
    }
    case kDefeatHero: return hero(int32_t(q.target), kRed);
    case kBeHero: return hero(int32_t(q.value), kYellow);
    case kDefeatMonster: {
        const uint32_t at = q.target;
        const int32_t x = int32_t(at & 0x3ff), y = int32_t(at >> 16 & 0x3ff), z = int32_t(at >> 26 & 1);
        const std::vector<map::MapCell>& cells = d.o.Game().map.map.body.cells;
        // the game's cell of a packed place: the numbers signed, not checked
        const int32_t sx = int32_t(at << 22) >> 22, sy = int32_t(at << 6) >> 22, sz = int32_t(at << 2) >> 28;
        const int64_t cell = (int64_t(sz) * d.o.world.mapHeight + sy) * d.o.world.mapWidth + sx;
        if (cell < 0 || size_t(cell) >= cells.size()) return -1;
        c.Creature(middle - kCreatureHalf, kFirstRow, q.monster, int32_t(cells[size_t(cell)].setup & kMonsterBits), false);
        d.Text(map::FormatText("(%d, %d, %d)", {x, y, z}).value_or(""), kAfterSmallRow, kRed);
        return kAfterMonster;
    }
    case kArtifacts: {
        int x = (width - int(q.artifacts.size()) * kLargeStep) / 2;
        for (int32_t artifact : q.artifacts) {
            c.Artifact(x, kFirstRow, artifact);
            x += kLargeStep;
        }
        return kAfterArtifacts;
    }
    case kCreatures: {
        const size_t count = q.creatureCounts.size();
        if (q.creatureTypes.size() < count) return -1;
        int x = (width - int(count) * kSmallStep) / 2;
        for (size_t i = 0; i < count; ++i) {
            c.Creature(x, kFirstRow, q.creatureTypes[i], q.creatureCounts[i], false);
            x += kSmallStep;
        }
        return kAfterSmallRow;
    }
    case kResources: c.Resources(kFirstRow, q.resources.data()); return kAfterSmallRow;
    case kBePlayer: {
        const auto& colours = d.o.world.quests->playerColors;
        if (q.value >= colours.size()) return -1;
        if (res::Def* crest = c.ui.GetSprite(kPlayerCrest)) {
            const int w = int(crest->width), h = int(crest->height);
            c.ui.Dispose(crest);
            c.Picture(kPlayerCrest, int(q.value), middle - kPortraitHalf, kFirstRow, w, h);
            c.Frame(middle - kPortraitHalf - 1, kFirstRow - 1, kCrestFrame, h + kAround);
        }
        // the mod takes the creatures' line of the texts for the player's
        d.Named(kCreatures, colours[q.value], kUnderPortrait, kYellow);
        return kAfterPortrait;
    }
    default: return kFirstRow;
    }
}

// The last day as a date, or that it is past.
void DrawDeadline(const Drawing& d, int y) {
    constexpr int kDaysInWeek = 7, kWeeksInMonth = 4, kDaysInMonth = kDaysInWeek * kWeeksInMonth;
    constexpr int kTextMonth = 63, kTextWeek = 64, kTextDay = 65;  // genrltxt.txt
    const map::GameDate& date = d.o.Game().date;
    const int32_t today = date.day - 1 + ((date.week - 1) + (date.month - 1) * kWeeksInMonth) * kDaysInWeek;
    const int32_t last = d.quest.deadline;
    if (today < last) {
        const SodSpCanvas& c = d.c;
        d.Text(map::FormatText("%s: %d, %s: %d, %s: %d",
                               {c.GeneralLine(kTextMonth), last / kDaysInMonth + 1, c.GeneralLine(kTextWeek),
                                last / kDaysInWeek % kWeeksInMonth + 1, c.GeneralLine(kTextDay), last % kDaysInWeek + 1})
                   .value_or(""),
               y, kYellow);
        return;
    }
    const std::string& text = d.Line(kTooLateLine);
    d.Text(text.substr(0, text.find('.') == std::string::npos ? text.size() : text.find('.') + 1), y, kRed);
}

// Morale or luck: the picture on a darkened square, its change below.
void DrawMood(SodSpCanvas& c, const char* picture, int8_t change, int y, int frameY) {
    constexpr int kNoChangeFrame = 3, kPicture = 0x2a, kSquare = 0x2c, kHalf = 0x15;
    const int x = c.Width() / 2 - kHalf;
    c.image.Darken(x, y, kSquare, kSquare);
    c.Picture(picture, uint8_t(change) + kNoChangeFrame, x, y + 1, kPicture, kPicture);
    c.Frame(x - 1, frameY, kSquare, kSquare);
    // a fall has the minus of the format and its own
    c.SmallText((change > 0 ? "+" : "-") + std::to_string(change), kTextX, y + kSquare, c.Width() - kEdges, kLineHeight,
                change > 0 ? kYellow : kRed, kCentreAll);
}

void DrawReward(SodSpCanvas& c, const map::SeerHut& hut) {
    const int y = c.Height() - 0x4b;
    switch (hut.rewardType) {
    case kExperience: c.PrimarySkill(kMiddle, y, kExperienceFrame, hut.reward); break;
    case kMana: c.PrimarySkill(kMiddle, y, kManaFrame, hut.reward); break;
    case kMorale: DrawMood(c, kMoralePicture, int8_t(hut.reward), y, y - 1); break;
    case kLuck: DrawMood(c, kLuckPicture, int8_t(hut.reward), y, y); break;
    case kResource: c.Resource(kMiddle, y, hut.reward, hut.reward2); break;
    case kPrimarySkill: c.PrimarySkill(kMiddle, y, PrimaryFrame(hut.reward), int8_t(hut.reward2)); break;
    // the mod counts the level from 0, the hut from 1: the picture is of the next level
    case kSecondarySkill: c.SecondarySkill(kMiddle, y, hut.reward, hut.reward2); break;
    case kArtifact: c.Artifact(kMiddle, y, hut.reward); break;
    case kSpell: c.Spell(kMiddle, y, hut.reward); break;
    case kCreature: c.Creature(kMiddle, y, hut.reward, uint16_t(hut.reward2), true); break;
    default: c.Nothing(y); break;
    }
}

Result Quest(const Object& o, int32_t index, const map::SeerHut* hut) {
    constexpr int kWidth = 0x78, kHeight = 0x78;
    if (index == -1) {
        SodSpCanvas c = Make(o, kWidth, kHeight);
        c.Nothing();
        return Show(c);
    }
    const std::vector<map::Quest>& quests = o.Lists().quests;
    if (index < 0 || size_t(index) >= quests.size() || !o.world.quests || !o.world.quests->seerHut) return Result::kNotReproduced;
    const map::Quest& quest = quests[size_t(index)];
    const Size size = SizeOf(quest);
    const int height = (hut ? 0xa0 : 0x3c) + size.height + (quest.deadline != -1 ? kDeadlineHeight : 0);
    SodSpCanvas c(o.world, size.width, height, o.title);
    if (hut) {
        const int player = o.world.quick->screens->localPlayer;
        HdBox::EdgesOn(c.image, c.ui, 0, 0, size.width, height - kRewardHeight, player);
        HdBox::EdgesOn(c.image, c.ui, 0, height - kRewardHeight, size.width, kRewardHeight, player);
    }
    const Drawing d{o, quest, c};
    const int next = DrawTask(d);
    if (next < 0) return Result::kNotReproduced;
    if (quest.deadline != -1) DrawDeadline(d, next);
    if (hut) DrawReward(c, *hut);
    return Show(c);
}
}  // namespace

Result SeerHut(const Object& o) {
    const std::vector<map::SeerHut>& huts = o.Lists().seerHuts;
    if (o.setup >= huts.size()) return Result::kNotReproduced;
    return Quest(o, huts[o.setup].quest, &huts[o.setup]);
}

Result QuestGuard(const Object& o) {
    const std::vector<map::QuestGuard>& guards = o.Lists().questGuards;
    if (o.setup >= guards.size()) return Result::kNotReproduced;
    return Quest(o, guards[o.setup].quest, nullptr);
}

}  // namespace h3::ui::screens::sodsp

#include "h3/ui/combat/combat_results.h"
#include "h3/mod/options.h"
#include "h3/combat/spell_effects.h"

#include <cstdio>
#include <cstring>

#include "h3/game/hero_level.h"
#include "h3/ui/screens/screen.h"

namespace h3::ui {

const char* const kCombatResultMusic[kCombatResults] = {"win battle",     "losecombat",       "defend castle",
                                           "retreat battle", "surrender battle", "losecastle"};

namespace {

// GENERAL_TEXT_* the window narrates with.
enum : int32_t {
    kTextNone = 32,
    kTextEnemySurrendered = 303,
    kTextEnemyFled = 304,
    kTextVictory = 305,
    kTextExperience = 306,
    kTextHeroSurrendered = 307,
    kTextHeroFled = 308,
    kTextHeroDefeated = 309,
    kTextArmySurrendered = 310,
    kTextArmyFled = 311,
    kTextArmyDefeated = 312,
    kTextCasualties = 408,
    kTextAttacker = 409,
    kTextDefender = 410,
    kTextVictorious = 411,
    kTextDefeated = 412,
};
// font::TColor
constexpr int kPrimary = 1, kWhite = 4, kHeadingHighlight = 8;
constexpr int32_t kArrowTower = combat::kArrowTower;  // CREATURE_ARROW_TOWER
constexpr int32_t kNoCreature = Raw(content::CreatureId::None);  // an empty slot
// The creature portrait DEFs (TwCrPort, cprsmall): creature t is frame t + 2 (0 and 1: the empty slot, the random one).
constexpr int32_t kPortraitFrameBias = 2;
constexpr int kAcceptKey = kKeyEnter, kCloseKey = kKeyEscape;
constexpr int kMaxLossIcons = 7;

std::string HeroName(const game::HeroState& h) { return game::HeroNameText(h); }

}  // namespace

// TCombatResultsWindow::TCombatResultsWindow GOG 0x4702d0
CombatResultsWindow::CombatResultsWindow(Ui& u, const CombatResultsInputs& in)
    : Window(u, 165, 19, 470, 561, 0x10), in_(in) {
    // Inlined here: heroWindow::heroWindow 0x5fe9f0 (Window), bitmapBorder::bitmapBorder 0x4502d0,
    // textWidget::textWidget 0x5bc280, iconWidget::iconWidget 0x4ea720, button::button 0x455ef0 (our widget classes);
    // m_widgets' growth 0x404140, 0x48d940, 0x54d120 (vector insert) and memError 0x4f42c0 (std::vector).
    // Inlined here: game::getLocalPlayerGamePos 0x4cea20 (the inputs' localPlayer, computed by the caller).
    const game::GameDatabase& db = *in.db;
    const combat::Battle& b = *in.battle;
    auto general = [&db](int32_t line) { return screens::TextLine(db.texts, game::TextFileId::General, line); };
    const game::HeroState* myHero = in.mySide == 0 ? in.attacker : in.defender;

    BitmapBorder* background = Own(std::make_unique<BitmapBorder>(u, 0, 0, 470, 561, kBackground, "CPResult.pcx", 0x800));
    background->SetPlayerColors(in.localPlayer);
    Own(std::make_unique<TextWidget>(u, 0, 290, 466, 100, general(kTextCasualties), "BigFont.fnt", kHeadingHighlight,
                                     kBackground, 1, 0, 8));
    Own(std::make_unique<TextWidget>(u, 0, 320, 466, 100, general(kTextAttacker), "BigFont.fnt", kWhite, kBackground, 1,
                                     0, 8));
    Own(std::make_unique<TextWidget>(u, 0, 412, 466, 100, general(kTextDefender), "BigFont.fnt", kWhite, kBackground, 1,
                                     0, 8));

    // A side without a hero: its strongest stack by the AI value (slot 0 when none is worth anything), named in the
    // plural when more than one stack is on the side (the arrow towers do not count), with the creature's portrait.
    auto strongest = [&](int side, int& stacks) {
        int32_t amount = 0, slot = 0;
        stacks = 0;
        for (int i = 0; i < combat::kSideStacks; ++i) {
            const combat::BattleStack& s = b.stacks[size_t(side)][size_t(i)];
            if (s.type == kNoCreature || s.type == kArrowTower) continue;
            ++stacks;
            if (s.info.aiValue > amount) {
                amount = s.info.aiValue;
                slot = i;
            }
        }
        return slot;
    };
    auto stackName = [&](int side, int slot, int stacks) -> std::string {
        const int32_t type = b.stacks[size_t(side)][size_t(slot)].type;
        if (type >= 0 && size_t(type) < db.creatures.size())
            return stacks > 1 ? db.creatures[size_t(type)].namePlural : db.creatures[size_t(type)].nameSingular;
        // m_monInfo's name pointers: a type outside the table has the exe's row army::initialize copied (oor-battle:
        // "ah06_.def" / "ah05_.def" for -596). A null pointer is textWidget's empty text (556's); a pointer the exe
        // does not map (150's 8, 151's 0x28, 603's 0x16) faults in the original's text copy: refused. An empty slot
        // (type -1: the image's zeroed record) or an unknown row: refused.
        const std::optional<int32_t> name =
            type != -1 && in.tables && in.tables->exe
                ? game::CreatureRowI32(*in.tables, type, stacks > 1 ? 0x18 : 0x14)
                : std::nullopt;
        if (!name || (*name != 0 && !in.tables->exe->At(uint32_t(*name), 1))) {
            refused = true;
            return "";
        }
        return *name == 0 ? std::string() : in.tables->exe->CString(uint32_t(*name));
    };
    // akHeroTraits[picture].m_large_portrait_name unchecked: past the 163 rows (a picture byte of a hacked map or save)
    // a 0 dword draws no portrait (bitmapBorder without a name, QR1-T1). Refused: a pointer names a resource
    // GetBitmap816 does not find, and default.pcx is smaller than the 58 x 64 border, so the draw reads past its heap
    // buffer (the image faulted at Bitmap816::Draw 0x44fd1f); any other value faults reading the name.
    auto heroPortrait = [&](const game::HeroState& h) -> const char* {
        const game::PortraitRef p = game::HeroPortraitAt(db, h.picture, true);
        if (p.kind == game::PortraitKind::Null) return nullptr;
        if (h.picture >= db.heroPortraits.size()) {
            refused = true;
            return nullptr;
        }
        return game::HeroPortraitName(db, h.picture, true);
    };
    if (in.attacker) {
        Own(std::make_unique<TextWidget>(u, 89, 37, 115, 20, HeroName(*in.attacker).c_str(), "smalfont.fnt", kWhite,
                                         kAttackerName, 0, 0, 8));
        Own(std::make_unique<BitmapBorder>(u, 21, 38, 58, 64, kAttackerPortrait, heroPortrait(*in.attacker), 0x800));
    } else {
        int stacks = 0;
        const int slot = strongest(0, stacks);
        Own(std::make_unique<TextWidget>(u, 89, 37, 115, 20, stackName(0, slot, stacks).c_str(), "smalfont.fnt", kWhite,
                                         kAttackerName, 0, 0, 8));
        IconWidget* p = Own(std::make_unique<IconWidget>(u, 21, 38, 58, 64, kAttackerPortrait, "TwCrPort.def", 0, 0,
                                                         false, 0, 0x10));
        p->SetIconFrame(b.stacks[0][size_t(slot)].type + kPortraitFrameBias);
    }
    Own(std::make_unique<TextWidget>(u, 83, 112, 65, 20, nullptr, "smalfont.fnt", kWhite, kAttackerStatus, 2, 0, 8));
    if (in.defender) {
        Own(std::make_unique<TextWidget>(u, 266, 37, 115, 20, HeroName(*in.defender).c_str(), "smalfont.fnt", kWhite,
                                         kDefenderName, 2, 0, 8));
        Own(std::make_unique<BitmapBorder>(u, 392, 38, 58, 64, kDefenderPortrait, heroPortrait(*in.defender), 0x800));
    } else {
        int stacks = 0;
        const int slot = strongest(1, stacks);
        Own(std::make_unique<TextWidget>(u, 266, 37, 115, 20, stackName(1, slot, stacks).c_str(), "smalfont.fnt",
                                         kWhite, kDefenderName, 2, 0, 8));
        IconWidget* p = Own(std::make_unique<IconWidget>(u, 392, 38, 58, 64, kDefenderPortrait, "TwCrPort.def", 0, 0,
                                                         true, 0, 0x10));
        p->SetIconFrame(b.stacks[1][size_t(slot)].type + kPortraitFrameBias);
    }
    // The defender's status repeats the defender name's rectangle (the original's).
    Own(std::make_unique<TextWidget>(u, 266, 38, 115, 20, nullptr, "smalfont.fnt", kWhite, kDefenderStatus, 0, 0, 8));
    Own(std::make_unique<TextWidget>(u, 17, 116, 84, 20, general(in.winningSide == 0 ? kTextVictorious : kTextDefeated),
                                     "smalfont.fnt", kPrimary, kBackground, 1, 0, 8));
    Own(std::make_unique<TextWidget>(u, 367, 116, 84, 20, general(in.winningSide == 1 ? kTextVictorious : kTextDefeated),
                                     "smalfont.fnt", kPrimary, kBackground, 1, 0, 8));

    // The result line (g_text) and the result's music and video.
    std::string text;
    char buf[768];
    if (in.mySide == in.winningSide) {
        text = general(in.surrendered ? kTextEnemySurrendered : in.retreated ? kTextEnemyFled : kTextVictory);
        if (myHero) {
            std::snprintf(buf, sizeof buf, general(kTextExperience), HeroName(*myHero).c_str(), int(in.experience));
            text += buf;
        }
        if (in.isSiege && myHero == in.defender) {
            videoId = 4;
            combatResult = kResultDefendCastle;
        } else {
            videoId = 0;
            combatResult = kResultWin;
        }
    } else if (myHero) {
        std::snprintf(buf, sizeof buf,
                      general(in.surrendered ? kTextHeroSurrendered : in.retreated ? kTextHeroFled : kTextHeroDefeated),
                      HeroName(*myHero).c_str());
        text = buf;
        if (in.isSiege && myHero == in.defender) {
            videoId = 1;
            combatResult = kResultLoseCastle;
        } else if (in.surrendered) {
            videoId = 3;
            combatResult = kResultSurrender;
        } else if (in.retreated) {
            videoId = 2;
            combatResult = kResultRetreat;
        } else {
            videoId = 5;
            combatResult = kResultLose;
        }
    } else {
        text = general(in.surrendered ? kTextArmySurrendered : in.retreated ? kTextArmyFled : kTextArmyDefeated);
        if (in.isSiege) {
            videoId = 1;
            combatResult = kResultLoseCastle;
        } else if (in.surrendered) {
            videoId = 3;
            combatResult = kResultSurrender;
        } else if (in.retreated) {
            videoId = 2;
            combatResult = kResultRetreat;
        } else {
            videoId = 5;
            combatResult = kResultLose;
        }
    }
    Own(std::make_unique<TextWidget>(u, 68, 202, 332, 70, text.c_str(), "smalfont.fnt", kWhite, kResults, 5, 0, 8));

    // The losses: (creature, count) per side in the order the creatures first appear in the slots.
    int32_t lossTypes[combat::kSides][combat::kSideStacks] = {}, lossCounts[combat::kSides][combat::kSideStacks] = {},
            rows[combat::kSides] = {};
    for (int side = 0; side < combat::kSides; ++side) {
        for (int i = 0; i < combat::kSideStacks; ++i) {
            const combat::BattleStack& s = b.stacks[size_t(side)][size_t(i)];
            const int32_t amount = s.startCount - s.count;
            // SoD_SP's RealKills (LoHook 0x4708f7): no clones and summoned stacks among the losses, in single player.
            if ((s.info.flags & (combat::kClone | combat::kSummoned)) && !mod::Multiplayer() &&
                mod::SodSp(&mod::Options::SodSp::realKills)) {
                mod::NoteChange("RealKills");
                continue;
            }
            if (s.type == kNoCreature || amount <= 0) continue;
            int row = 0;
            while (row < rows[side] && lossTypes[side][row] != s.type) ++row;
            if (row < rows[side]) {
                lossCounts[side][row] += amount;
            } else {
                lossTypes[side][row] = s.type;
                lossCounts[side][row] = amount;
                ++rows[side];
            }
        }
    }
    for (int side = 0; side < combat::kSides; ++side) {
        const int rowY = side ? 440 : 343;
        if (rows[side] <= 0)
            Own(std::make_unique<TextWidget>(u, 42, rowY + 10, 384, 36, general(kTextNone), "smalfont.fnt", kPrimary,
                                             kBackground, 1, 0, 8));
        const int shown = rows[side] < kMaxLossIcons ? rows[side] : kMaxLossIcons;
        const int firstX = (468 - 42 * shown) / 2 + 11;
        for (int row = 0; row < shown; ++row) {
            const int x0 = firstX + 42 * row;
            Own(std::make_unique<IconWidget>(u, x0, rowY, 32, 32, kBackground, "cprsmall.def",
                                             lossTypes[side][row] + kPortraitFrameBias, 0, false, 0, 0x10));
            // SoD_SP loaded (LoHook 0x470d82): more than 9999 in thousands.
            const int32_t lost = lossCounts[side][row];
            const bool thousands = lost > 9999 && mod::SodSpLoaded();
            std::snprintf(buf, sizeof buf, thousands ? "%dk" : "%d", int(thousands ? lost / 1000 : lost));
            Own(std::make_unique<TextWidget>(u, x0 - 5, rowY + 38, 32, 32, buf, "smalfont.fnt", kPrimary, kBackground, 1,
                                             0, 8));
        }
    }

    Own(std::make_unique<BitmapBorder>(u, 384, 506, 66, 32, kBackground, "Box64x30.pcx", 0x800));
    Button* accept = Own(std::make_unique<Button>(u, 385, 507, 64, 30, kAccept, "iOkay.def", 0, 1, false, 0, 2));
    accept->SetHotkey(kAcceptKey);
    accept->SetHotkey(kCloseKey);
    if (!in.replayQuestion.empty()) {  // HD's HiHook 0x46fe20 (0x010895b0), after the original's constructor
        constexpr int kRowY = 506, kRowHeight = 32, kQuestionX = 92, kQuestionWidth = 286;
        constexpr int kFrameX = 20, kFrameWidth = 66, kButtonX = kFrameX + 1, kButtonY = kRowY + 1, kButtonWidth = 64, kButtonHeight = 30;
        const size_t first = widgets.size();
        Own(std::make_unique<TextWidget>(u, kQuestionX, kRowY, kQuestionWidth, kRowHeight, in.replayQuestion.c_str(), "medfont.fnt", kPrimary, 0, 5, 0,
                                         8));
        Own(std::make_unique<BitmapBorder>(u, kFrameX, kRowY, kFrameWidth, kRowHeight, 0, "Box64x30.pcx", 0x800));
        Own(std::make_unique<Button>(u, kButtonX, kButtonY, kButtonWidth, kButtonHeight, kReplay, "iCANCEL.def", 0, 1, true, kCloseKey, 2));
        for (size_t i = first; in.watched && i < widgets.size(); ++i) widgets[i]->status &= ~kStDrawn, unseen_.push_back(widgets[i]);
    }
    for (Widget* wd : widgets) AddWidget(wd, -1);
    if (in_.videoOpen) in_.videoOpen(videoId);
}

// TCombatResultsWindow::~TCombatResultsWindow GOG 0x471a70
CombatResultsWindow::~CombatResultsWindow() {
    DeleteWidgets();  // then heroWindow::~heroWindow 0x5fea80 (Window's destructor)
}

// TCombatResultsWindow::open GOG 0x471af0
int CombatResultsWindow::Open(int newPriority, bool update) {
    const int result = Window::Open(newPriority, false);  // heroWindow::open 0x5feae0
    DrawWindow(false, kAllWidgetsLow, kAllWidgetsHigh);
    ui.host->VideoDrawCurrentFrame();
    if (update) ui.wm->UpdateFull(0, 0, Layout().w, Layout().h);  // HD patches the limits (0x47167a, 0x47167f)
    return result;
}

void CombatResultsWindow::ShowReplay() {
    if (unseen_.empty()) return;
    for (Widget* w : unseen_) w->status |= kStDrawn;
    unseen_.clear();
    DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
}

// TCombatResultsWindow::close GOG 0x471b50 (videoClose GOG 0x5975f0)
void CombatResultsWindow::Close(bool update) {
    if (in_.videoClose) in_.videoClose();
    Window::Close(update);  // heroWindow::close 0x5fec60
}

// TCombatResultsWindow::doModal GOG 0x471b70
void CombatResultsWindow::RunModal() { ui.wm->DoDialog(this, ResultsHandler, 0); }

// combatResultsWindowHandler GOG 0x471b90
int CombatResultsWindow::ResultsHandler(Message& msg) {
    CombatResultsWindow& w = *static_cast<CombatResultsWindow*>(msg.window);
    bool exit = false;
    w.ui.host->PollSound();
    if (msg.id != kMsgKeyDown && msg.id == kMsgWidget && msg.codeX == kEvDeselect && msg.codeY == kAccept) exit = true;
    // Inlined here: GameTime::get GOG 0x4f82e0 (GameTime::isPast: Ui::IsPast over Ui::Time)
    if (w.dialogDeadline > 0 && w.ui.IsPast(w.dialogDeadline)) {
        msg.codeY = kAccept;
        exit = true;
    }
    if (!exit) return kConsume;
    msg.id = kMsgWidget;
    w.ui.wm->dialogReturn = msg.codeY;
    msg.codeY = kEvEndDialog;
    msg.codeX = kEvEndDialog;
    w.dialogDeadline = 0;
    return kForward;
}

}  // namespace h3::ui

#include "h3/ui/menu/high_scores.h"

#include <cstdio>
#include <cstring>

#include "h3/mod/options.h"
#include "h3/ui/screens/sodsp_options_window.h"
#include "h3/ui/sprite.h"

namespace h3::ui::menu {

namespace {
// genrltxt.txt lines.
constexpr int kTextScore = 76, kTextRank = 434, kTextPlayer = 435, kTextLand = 436, kTextDays = 437,
              kTextResetPrompt = 667, kTextCampaign = 673, kTextHighScoreName = 97, kTextCheater = 261;
constexpr int kPrimary = 1, kHeadingHighlight = 8;
constexpr uint32_t kCentered = 1 | 4;
constexpr int kReturnAccept = 0x7805;

HighScoreWindow* g_highScoreWindow = nullptr;  // 0x6991c0
const RegisterWindowGlobal kRegister_g_highScoreWindow(&g_highScoreWindow);

void Hide(Widget* w) { w->SendMessage(kCmdClearStatus, kStActive | kStDrawn); }
void Show(Widget* w) { w->SendMessage(kCmdSetStatus, kStActive | kStDrawn); }
}  // namespace

void ResetHighScores(const game::HighScores& defaults, HighScoreState& state) {
    state.rows = {};
    for (int i = 0; i < kHighScoreRows; ++i) {
        const auto copy = [](const game::HighScoreRecord& from, HighScoreRow& to) {
            std::memcpy(to.name.data(), from.name, 41);
            std::memcpy(to.land.data(), from.place, 41);
            to.days = from.days;
            to.score = from.score;
        };
        copy(defaults.scenario[size_t(i)], state.rows[1][size_t(i)]);
        copy(defaults.campaign[size_t(i)], state.rows[0][size_t(i)]);
    }
}

namespace {
// highScoreManager::HighScoreRec's fields in HiScore.dat (the record as it is in memory).
constexpr size_t kRecName = 0x00, kRecLand = 0x29, kRecPad52 = 0x52, kRecScore = 0x54, kRecDays = 0x58,
                 kRecDifficulty = 0x5c, kRecCheated = 0x60, kRecPad61 = 0x61;
constexpr size_t kRecTextBytes = 41, kRecIntBytes = sizeof(int32_t);
}  // namespace

std::array<uint8_t, kHighScoreFileBytes> HighScoresToBytes(const HighScoreState& state) {
    std::array<uint8_t, kHighScoreFileBytes> b{};
    for (size_t t = 0; t < kHighScoreTables; ++t)
        for (size_t i = 0; i < size_t(kHighScoreRows); ++i) {
            uint8_t* e = b.data() + (t * kHighScoreRows + i) * kHighScoreRowBytes;
            const HighScoreRow& row = state.rows[t][i];
            std::memcpy(e + kRecName, row.name.data(), kRecTextBytes);
            std::memcpy(e + kRecLand, row.land.data(), kRecTextBytes);
            std::memcpy(e + kRecPad52, row.pad52.data(), kHighScorePad52Bytes);
            std::memcpy(e + kRecScore, &row.score, kRecIntBytes);
            std::memcpy(e + kRecDays, &row.days, kRecIntBytes);
            std::memcpy(e + kRecDifficulty, &row.difficulty, kRecIntBytes);
            e[kRecCheated] = row.cheated;
            std::memcpy(e + kRecPad61, row.pad61.data(), kHighScorePad61Bytes);
        }
    return b;
}

void HighScoresFromBytes(const uint8_t* bytes, size_t size, HighScoreState& state) {
    std::array<uint8_t, kHighScoreFileBytes> b = HighScoresToBytes(state);
    std::memcpy(b.data(), bytes, size < b.size() ? size : b.size());
    for (size_t t = 0; t < kHighScoreTables; ++t)
        for (size_t i = 0; i < size_t(kHighScoreRows); ++i) {
            const uint8_t* e = b.data() + (t * kHighScoreRows + i) * kHighScoreRowBytes;
            HighScoreRow& row = state.rows[t][i];
            std::memcpy(row.name.data(), e + kRecName, kRecTextBytes);
            std::memcpy(row.land.data(), e + kRecLand, kRecTextBytes);
            std::memcpy(row.pad52.data(), e + kRecPad52, kHighScorePad52Bytes);
            std::memcpy(&row.score, e + kRecScore, kRecIntBytes);
            std::memcpy(&row.days, e + kRecDays, kRecIntBytes);
            std::memcpy(&row.difficulty, e + kRecDifficulty, kRecIntBytes);
            row.cheated = e[kRecCheated];
            std::memcpy(row.pad61.data(), e + kRecPad61, kHighScorePad61Bytes);
        }
}

std::string HighScoreWindow::CreatureImage(int index, int type) {
    // host: monsterImage - NewfullMap::findObjectType GOG 0x505ea0 (MONSTER, the rank's creature: its image name)
    const int32_t score = world.state->rows[size_t(type)][size_t(index)].score;
    const std::optional<int32_t> creature = campaign::MonType(score, type, *world.scores);
    if (!creature) {
        world.menu->screens->Refuse(__LINE__);  // past the creature table
        return "";
    }
    std::string image = world.monsterImage(*creature);
    // ADV-F21: no record of the creature (a modded objects.txt): findObjectType returns entry -1 of the type's list.
    // With no MONSTER rows at all the list's buffer is NULL and the caller's [eax+4] read faults (the window never
    // draws); with other rows it reads the heap bytes before the buffer as a name. Neither is modelled: refuse.
    if (image.empty()) world.menu->screens->Refuse(__LINE__);
    return image;
}

// THighScoreWindow::THighScoreWindow GOG 0x4e9880 (with highScoreCreatureImageName).
HighScoreWindow::HighScoreWindow(HighScoreWorld& w) : Window(*w.menu->screens->ui, 0, 0, 800, 600, 0), world(w) {
    isStandard = w.state->type == 1;
    // host: Time - GameTime::get GOG 0x4f82e0 (the creatures' animation clock)
    lastServe = ui.Time();
    g_highScoreWindow = this;
    Button* okay = Own(std::make_unique<Button>(ui, 726, 346, 41, 199, kOk, "HiScExt.def", 0, 1, false, 28, kButtonStyle));
    okay->SetHotkey(1);
    Own(std::make_unique<Button>(ui, 726, 114, 41, 199, kReset, "HiScRes.def", 0, 1, false, 0, kButtonStyle));
    Own(std::make_unique<Button>(ui, 31, 114, 41, 199, kCampaign, "HiScCam.def", 0, 1, false, 46, kButtonStyle));
    Own(std::make_unique<Button>(ui, 31, 346, 41, 199, kStandard, "HiScSta.def", 0, 1, false, 31, kButtonStyle));
    for (int type : {1, 0})
        for (int i = 0; i < kHighScoreRows; ++i) {
            const std::string image = CreatureImage(i, type);
            IconWidget* icon = Own(std::make_unique<IconWidget>(ui, 649, 26 + 50 * i, 64, 64, (type ? 1004 : 1015) + i,
                                                                image.c_str(), 0, 0, false, 0, IconWidget::kPlain));
            Hide(icon);
            creatures[size_t(type)][size_t(i)] = icon;
        }
    for (Widget* wd : widgets) AddWidget(wd, -1);
    back[0] = ui.GetBitmap816("hiscore2.pcx");
    back[1] = ui.GetBitmap816("hiscore.pcx");
    mediumFont = ui.GetFont("medfont.fnt");
    for (int i = 0; i < kHighScoreRows; ++i) Show(creatures[isStandard ? 1 : 0][size_t(i)]);
}

HighScoreWindow::~HighScoreWindow() {
    ui.Dispose(back[1]);
    ui.Dispose(back[0]);
    ui.Dispose(mediumFont);
    DeleteWidgets();
}

void HighScoreWindow::DoModal(bool) {
    Update();
    ui.wm->DoDialog(this, &HighScoreWindow::ScoreHandler, 0);
}

void HighScoreWindow::Update() {
    GetWidget(kStandard)->SendMessage(kCmdClearStatus, kStHighlighted);
    GetWidget(kCampaign)->SendMessage(kCmdClearStatus, kStHighlighted);
    GetWidget(isStandard ? kStandard : kCampaign)->SendMessage(kCmdSetStatus, kStHighlighted);
    // SoD_SP's own writes at its start (0x1000fa70, ten sites in update, no option): the campaigns' table is drawn on the
    // scenarios' picture and has their column of days too.
    const bool withDays = isStandard || mod::SodSpLoaded();
    if (!isStandard && withDays) mod::NoteChange("SoD_SP: the campaigns' days");
    if (res::Pcx8Resource* b = back[withDays ? 1 : 0]) DrawPcx8(b->pcx, x, y, width, height, ui.Screen(), 0, 0, false);
    screens::ScreenWorld& sw = *world.menu->screens;
    Bitmap16& screen = ui.Screen();
    const res::TextSurface surface = screen.Text();
    const auto draw = [&](const char* s, int x0, int y0, int w0, int color) {
        if (!mediumFont) return;
        mediumFont->SetSignedIndex(ui.signedFontIndex);
        bool hung = false, notReproduced = false;
        mediumFont->DrawBoundedString(s, surface, x0, y0, w0, 0x1a, color, kCentered, -1, &hung, &notReproduced);
        if (hung || notReproduced) ++ui.textNotReproduced;
    };
    // The days' column, where the campaigns' wider score stands alone, and the score's beside it.
    constexpr int kHeadY = 0xb, kDaysX = 0x213, kDaysW = 0x34, kScoreX = 0x259, kScoreW = 0x7a;
    draw(sw.General(kTextRank), 0x58, kHeadY, 0x3a, kPrimary);
    draw(sw.General(kTextPlayer), 0xa3, 0xb, 0x7a, kPrimary);
    draw(sw.General(isStandard ? kTextLand : kTextCampaign), 0x12f, 0xb, 0xd2, kPrimary);
    draw(sw.General(withDays ? kTextDays : kTextScore), kDaysX, kHeadY, withDays ? kDaysW : kScoreW, kPrimary);
    if (withDays) draw(sw.General(kTextScore), kScoreX, kHeadY, kDaysW, kPrimary);
    int i = 0;
    for (int y0 = 0x35; y0 < 0x25b; ++i, y0 += 0x32) {
        const int color = world.state->ranks[isStandard ? 1 : 0] == i ? kHeadingHighlight : kPrimary;
        const HighScoreRow& row = world.state->rows[isStandard ? 1 : 0][size_t(i)];
        char text[768];
        std::snprintf(text, sizeof text, "%d", i + 1);
        draw(text, 0x58, y0, 0x3a, color);
        // The names are 41 bytes without a terminator when full: they run on into the next field (as strncpy left
        // them).
        std::string name(row.name.data(), strnlen(row.name.data(), 41));
        if (name.size() == 41) name += std::string(row.land.data(), strnlen(row.land.data(), 41));
        draw(name.c_str(), 0xa3, y0, 0x7a, color);
        std::string land(row.land.data(), strnlen(row.land.data(), 41));
        if (land.size() == 41) sw.Refuse(__LINE__);  // runs on into the padding and the score's bytes
        draw(land.c_str(), 0x12f, y0, 0xd2, color);
        std::snprintf(text, sizeof text, "%d", withDays ? row.days : row.score);
        draw(text, kDaysX, y0, withDays ? kDaysW : kScoreW, color);
        if (withDays) {
            std::snprintf(text, sizeof text, "%d", row.score);
            draw(text, kScoreX, y0, kDaysW, color);
        }
    }
}

void HighScoreWindow::UpdateCreatures() {
    for (int row = 0; row < kHighScoreRows; ++row) {
        Hide(creatures[isStandard ? 1 : 0][size_t(row)]);
        Hide(creatures[isStandard ? 0 : 1][size_t(row)]);
        Show(creatures[isStandard ? 1 : 0][size_t(row)]);
    }
    Update();
    DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
}

int HighScoreWindow::ScoreHandler(Message& msg) {
    HighScoreWindow* w = g_highScoreWindow;
    Ui& ui = w->ui;
    screens::SodSpOptionsKey(w->world.menu->Screens(), msg, kMsgKeyUp);
    bool endDialog = false;
    ui.host->PollSound();
    if (msg.id == kMsgKeyDown) {
        if (msg.codeX == kKeyEscape || msg.codeX == kKeyEnter) {
            msg.codeY = kOk;
            endDialog = true;
        }
    } else if (msg.id == kMsgWidget) {
        if (msg.codeX != kEvDeselect) return kConsume;
        switch (msg.codeY) {
        case kStandard:
            w->isStandard = true;
            w->UpdateCreatures();
            break;
        case kCampaign:
            w->isStandard = false;
            w->UpdateCreatures();
            break;
        case kReset: {
            screens::NormalDialogArgs a;
            a.text = w->world.menu->screens->General(kTextResetPrompt);
            a.type = 2;
            w->world.menu->Screens().NormalDialog(a);
            if (ui.wm->dialogReturn != kReturnAccept) return kConsume;
            ResetHighScores(w->world.menu->screens->db->texts.highScores, *w->world.state);
            // host: writeHighScores - fileError GOG 0x4f3a60 (the file not opened: an OK box)
            w->world.writeHighScores();
            for (int reset = 0; reset < kHighScoreRows; ++reset)
                for (int type : {1, 0}) {
                    IconWidget* icon = w->creatures[size_t(type)][size_t(reset)];
                    icon->SetSprite(w->CreatureImage(reset, type).c_str());
                    icon->SetIconFrame(0);
                }
            break;
        }
        case kOk: endDialog = true; break;
        default: break;
        }
    } else {
        const uint32_t now = ui.Time();
        if (long(now - w->lastServe) <= 200) return kConsume;
        w->lastServe = now;
        const size_t t = w->isStandard ? 1 : 0;
        for (int frame = 0; frame < kHighScoreRows; ++frame) {
            int& number = w->creatureFrames[t][size_t(frame)];
            IconWidget* creature = w->creatures[t][size_t(frame)];
            ++number;
            if (number >= SpriteFrames(*creature->sprite, 0)) number = 0;
            creature->SendMessage(kCmdSetIconFrame, number);
        }
        w->Update();
        w->DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
    }
    if (endDialog) {
        msg.id = kMsgWidget;
        ui.wm->dialogReturn = msg.codeY;
        msg.codeY = kEvEndDialog;
        msg.codeX = kEvEndDialog;
        return kForward;
    }
    return kConsume;
}

// ---- addScoreToHighScore 0x4e91d0 with CHSInputDlg ----

// CHighScoreEdit::CHighScoreEdit GOG 0x4e96a0: the name's text entry (no next or previous edit).
HighScoreEdit::HighScoreEdit(Ui& u)
    : TextEntry(u, 18, 105, 199, 23, 40, "", "smalfont.fnt", 4, 4, nullptr, 0, HighScoreNameDialog::kField, 0x100, 0, 7, 5) {}

// CHighScoreEdit::onKeyPress 0x4e9710: only with the focus.
int HighScoreEdit::OnKeyPress(Message& msg) {
    if (!hasFocus) return 0;
    return TextEntry::OnKeyPress(msg);
}

HighScoreNameDialog::HighScoreNameDialog(Ui& u, const char* prompt) : WindowEx(u, 284, 194, 232, 212, 0x12) {
    widgets.reserve(3);
    Own(std::make_unique<BitmapBorder>(ui, 0, 0, width, height, 500, "HighName.pcx", kPictureBorder));
    auto edit = std::make_unique<HighScoreEdit>(ui);
    auto header = std::make_unique<TextWidget>(ui, 13, 13, 205, 100, prompt, "smalfont.fnt", 4, -1, 1, 0, kTextKind);
    field = Own(std::move(edit));
    Own(std::move(header));
    Own(std::make_unique<Button>(ui, 84, 143, 64, 32, kOkay, "mubchck.def", 0, 1, false, 28, kButtonStyle));
    rollover = Own(std::make_unique<TextWidget>(ui, 8, 186, 216, 18, nullptr, "smalfont.fnt", 1, kRollover, 1, 32, kTextKind));
    AddWidgetsToMessageStream();
    SetFocus(field->id);
    field->SetFocus(true);
    field->SetAutoDraw(true);
}

// onWidgetDeselect 0x4e9790 with onOK: an empty name is not taken while the field is active.
int HighScoreNameDialog::OnWidgetDeselect(int id, bool& exitFlag) {
    if (id != kOkay) return 0;
    if ((field->status & kStActive) && field->text.empty()) return 0;
    exitFlag = true;
    ui.wm->dialogReturn = 0x7802;
    return 1;
}

int AddScoreToHighScore(HighScoreWorld& w, const NewHighScore& s) {
    // Inlined here: playerData::getName GOG 0x4badb0 is the caller's (NewHighScore::playerName: PlayerDataName)
    HighScoreState& st = *w.state;
    uint8_t cheater = s.gameCheater ? 1 : 0;
    st.type = s.scoreType;
    if (s.scoreType < 0 || s.scoreType > 1) {
        w.menu->screens->Refuse(__LINE__);  // m_highScores[type] past the two tables
        return 0;
    }
    auto& rows = st.rows[size_t(s.scoreType)];
    int rank;
    if (!s.scoreType && s.campaignCheater) {
        cheater = 1;
        rank = 10;
    } else if (cheater) {
        rank = 10;
    } else {
        for (rank = 0; rank < 10; ++rank)
            if (s.score > rows[size_t(rank)].score || rows[size_t(rank)].score == -1) break;
    }
    if (rank < 10)
        for (int source = 9; source >= rank; --source) rows[size_t(source) + 1] = rows[size_t(source)];
    screens::ScreenWorld& sw = *w.menu->screens;
    sw.host->SetPointer(0, 0);
    sw.ui->host->ShowPointer(false);
    {
        HighScoreNameDialog dlg(*sw.ui, sw.General(kTextHighScoreName));
        dlg.field->SetText(s.playerName.c_str());
        dlg.DoModal(false);
        HighScoreRow& row = rows[size_t(rank)];
        row = HighScoreRow{};
        std::strncpy(row.name.data(), dlg.field->text.c_str(), 40);
        // Inlined here: heroWindow::deleteWidgets GOG 0x5ff510 (the dialog's destructor: Window's owned widgets freed)
    }
    HighScoreRow& row = rows[size_t(rank)];
    const char* land = cheater ? sw.General(kTextCheater) : s.land.c_str();
    // strcpy into the 41-byte land: a longer map name runs on into the score (the following fields are set after).
    if (std::strlen(land) > 40) sw.Refuse(__LINE__);
    std::strncpy(row.land.data(), land, 40);
    row.score = s.score;
    row.days = s.days;
    row.difficulty = s.difficulty;
    row.cheated = cheater;
    st.ranks[s.scoreType == 1 ? 1 : 0] = rank;
    // host: writeHighScores - fileError GOG 0x4f3a60 (the file not opened: an OK box)
    if (w.writeHighScores) w.writeHighScores();
    if (w.showHighScore) *w.showHighScore = 1;
    return 0;
}

}  // namespace h3::ui::menu

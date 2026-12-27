#pragma once
// The high scores window (homm3-decomp hiscore.cpp; GOG addresses): THighScoreWindow constructor 0x4e9880 (with
// highScoreCreatureImageName inlined), destructor 0x4e9dc0, update 0x4e9e50, doModal (inlined in viewHiScore 0x4e9110),
// highScoreWindowHandler 0x4ea1d0 with updateCreatures and, on Reset, resetHighScores 0x4e8fb0 and writeHighScores.
// Two tables of eleven rows (the campaigns', the scenarios'), each row with a creature whose rank the score gives
// (highScoreManager::getMonType 0x4e9830); the creatures animate every 200 ms.
// highScoreManager::addScoreToHighScore 0x4e91d0 with its name dialog CHSInputDlg (constructor inlined; destructor
// 0x4e9740, onWidgetDeselect 0x4e9790 with onOK, getRolloverWidget 0x4e97f0) and CHighScoreEdit (0x4e96a0, onKeyPress
// 0x4e9710; onNextEdit / onPrevEdit unused: no linked edits).
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>

#include "h3/campaign/score.h"
#include "h3/ui/menu/main_menu.h"

namespace h3::ui::menu {

// The rows of each high score table (m_highScores[2][11]).
constexpr int kHighScoreRows = 11;

// The tables (0 the campaigns', 1 the scenarios') and HighScoreRec's alignment gaps.
constexpr size_t kHighScoreTables = 2, kHighScorePad52Bytes = 2, kHighScorePad61Bytes = 3;

// highScoreManager::HighScoreRec (0x64).
struct HighScoreRow {
    std::array<char, 41> name{};  // +0x00
    std::array<char, 41> land{};  // +0x29
    std::array<uint8_t, kHighScorePad52Bytes> pad52{};  // +0x52: alignment, kept as HiScore.dat had it (the file is read and written raw)
    int32_t score = 0;            // +0x54
    int32_t days = 0;             // +0x58
    int32_t difficulty = 0;       // +0x5c
    uint8_t cheated = 0;          // +0x60
    std::array<uint8_t, kHighScorePad61Bytes> pad61{};  // +0x61: alignment, kept likewise
};
constexpr size_t kHighScoreRowBytes = 0x64;
constexpr size_t kHighScoreFileBytes = kHighScoreTables * kHighScoreRows * kHighScoreRowBytes;  // sizeof m_highScores

// highScoreManager (g_highScoreManager 0x6993cc): m_highScores[2][11] at +0x38 (0 the campaigns', 1 the scenarios'),
// m_highScoreType +0x8d0; g_highScoreRanks 0x67f1f4: the row added last in each table (highlighted), -1 none.
struct HighScoreState {
    std::array<std::array<HighScoreRow, kHighScoreRows>, 2> rows{};
    int32_t type = 1;
    std::array<int, 2> ranks{-1, -1};
};

// m_highScores as bytes: highScoreManager::open 0x4e90a0 reads DATA\HiScore.dat straight into the array (a short file
// leaves the rest as it was), writeHighScores writes the whole array (padding bytes included).
void HighScoresFromBytes(const uint8_t* bytes, size_t size, HighScoreState& state);
std::array<uint8_t, kHighScoreFileBytes> HighScoresToBytes(const HighScoreState& state);

struct HighScoreWorld {
    MenuWorld* menu = nullptr;
    HighScoreState* state = nullptr;
    const campaign::ScoreConstants* scores = nullptr;
    // NewfullMap::findObjectType(MONSTER, creature)->m_imageName: the adventure map sprite of a creature.
    std::function<std::string(int creature)> monsterImage;
    // writeHighScores: the tables into DATA\HiScore.dat.
    std::function<void()> writeHighScores;
    int* showHighScore = nullptr;  // g_showHighScore 0x69955c
};

// CHighScoreEdit: the name's edit box (40 characters).
class HighScoreEdit : public TextEntry {
public:
    explicit HighScoreEdit(Ui& ui);
    int OnKeyPress(Message& msg) override;
};

// CHSInputDlg (0x5c): HighName.pcx, the prompt (genrltxt 97), the name and the okay button.
class HighScoreNameDialog : public WindowEx {
public:
    enum : int { kField = 501, kOkay = 503, kRollover = 504 };
    HighScoreNameDialog(Ui& ui, const char* prompt);
    HighScoreEdit* field = nullptr;
    TextWidget* rollover = nullptr;

protected:
    int OnWidgetDeselect(int id, bool& exitFlag) override;
    TextWidget* GetRolloverWidget() override { return rollover; }
};

// What the end of a game hands addScoreToHighScore: the score, days, the difficulty's rating, the table (0 the
// campaigns', 1 the scenarios'), the land (the map's or the campaign's name), game::m_isCheater == 1, the campaign's
// cheater flag and the local player's name (getLocalPlayer()->getName()).
struct NewHighScore {
    int score = 0, days = 0, difficulty = 0, scoreType = 1;
    std::string land;
    bool gameCheater = false;
    bool campaignCheater = false;
    std::string playerName;
};

// addScoreToHighScore: the rank (a cheater's row is the 11th), the rows below moved down, the name asked, the row
// written, the rank highlighted, writeHighScores and g_showHighScore := 1.
int AddScoreToHighScore(HighScoreWorld& w, const NewHighScore& s);

// resetHighScores: the tables from CampHigh.txt (GameTexts::highScores), every other field 0.
void ResetHighScores(const game::HighScores& defaults, HighScoreState& state);

class HighScoreWindow : public Window {
public:
    enum : int { kOk = 0x7802, kCampaign = 1001, kStandard = 1002, kReset = 1003 };
    explicit HighScoreWindow(HighScoreWorld& world);
    ~HighScoreWindow() override;
    void DoModal(bool fadeIn = false) override;
    void Update();
    static int ScoreHandler(Message& msg);

    HighScoreWorld& world;
    std::array<std::array<IconWidget*, kHighScoreRows>, 2> creatures{};
    std::array<std::array<int, kHighScoreRows>, 2> creatureFrames{};
    bool isStandard = false;
    uint32_t lastServe = 0;
    std::array<res::Pcx8Resource*, 2> back{};
    res::Font* mediumFont = nullptr;

private:
    std::string CreatureImage(int index, int type);
    void UpdateCreatures();
};

}  // namespace h3::ui::menu

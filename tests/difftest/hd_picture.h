#pragma once
// Whole pictures of the game's windows against HD Mod's own, pixel by pixel, on the HD stand (re/notes/hd_mod.md "Whole
// pictures"). A test makes a Stage and runs the window's ordinary diff-test cases inside it: the image then draws with
// HD's code on a surface of the stand copy's size and colour depth, ours with HD's options as shipped on one alike. What
// each side has put on the screen is kept every time it takes a message, so every picture the player would see is
// compared, whatever way the two sides split it into updates.
//
// The stand (uistand::Stand) has one surface for the process: the HdPicture_ tests are run by themselves
// (h3_hdstand "HdPicture_"), once per stand copy.
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace hdpicture {

// Which of HD's modules draw: HD Mod with its packs as shipped, with SoD_SP or without it.
enum class Mods { kHd, kHdSodSp };

struct Rect {
    int l, t, r, b;
};

class Stage {
public:
    // name: the pictures' file names. H3_HD_DROP=0x...,0x...: injections left out (to find the one behind a difference).
    struct Setup {
        std::vector<uint32_t> leaveOut;  // injections (ENG) the test cannot run with, the reason where it is made
        std::vector<uint32_t> also;      // injections kept though their module (HD+, wzx_HW) is left out
        const char* without = nullptr;   // a module's hooks taken out of the chains they share with the kept ones
        std::vector<uint32_t> withoutAt;  // ... at these addresses only (empty: at all)
        bool plain = false;              // the test runs on uistand::Session alone: HD's pictures are made for each
        bool folders = false;            // HD.TE's folders in the lists of maps and saves, and what they stand on
        bool scenario = false;           // HD.TE's scenario window: the random map's page, names, titles, the hot seat's names
        bool invite = false;             // HD.UI.Tavern.InviteHero on: HD.TE's tavern (it ships off)
        bool battle = false;             // the combat screen: at the battle's place on the surface, on its canvas
        // HD's own waits (HD_SOD 0x01048960, 0x01048a10) lock the sound manager without asking whether there is one.
        bool soundManager = false;
    };
    Stage(const char* name, Mods mods, const Setup& setup = Setup());
    ~Stage();
    Stage(const Stage&) = delete;
    Stage& operator=(const Stage&) = delete;

    // Why the test cannot run here ("" it can).
    const std::string& Problem() const { return problem_; }
    // A rectangle of the surface that is not compared, with the reason: only for what the stand itself makes different.
    void Mask(Rect surface, const char* reason);
    // The pictures compared so far, and how many of them differed.
    int Compared() const;
    int Different() const;
    // A line for the test's output.
    void Print() const;

    struct State;

private:
    std::unique_ptr<State> state_;
    std::string problem_;
};

// Set by the run whose filter names the HdPicture_ tests: they change the process's stand for every test after them, so
// another run leaves them out.
inline bool& Asked() {
    static bool asked = false;
    return asked;
}

#ifdef H3_HD_STAND
// Inside a Stage: what of HD is in the image. A test that makes the game's state with the image's own code (a map loaded
// and set up) does it with HdDraws(false): of HD only the 32-bit colours, which every picture and palette loaded needs,
// and ours without options. HdDraws(true): the Stage's state again. Nothing without a Stage. The test's own patches of
// the image are to be taken away before a change and made after it.
void HdDraws(bool on);
// The pictures HD makes at the game's start, for a stand that is not the screens' one.
void MakeStartPictures();
// SoD_SP.lod of the stand copy, and the two DEFs of the battle's queue it holds put into the image's sprite cache, as the
// game has them after its start (the stand opens no archive of the packs). False: they could not be read.
std::string SodSpArchive();
bool LoadSodSpBattleSprites();
// Zeroes behind the frames of the image's DEF (its first group): what a frame past them draws no longer depends on the heap.
void RoomBehindFrames(const char* def, size_t count);
// SoD_SP's part of the image's combatManager::open (LoHook 0x462b63), which a test that makes the window itself never
// reaches: the cells of the battle's queue in the window at cm +0x132fc. After MakeImageBattleWindow.
void OpenSodSpBattlePanels();
// When the image's window is freed: the DLL keeps the freed widgets' addresses, and a battle without the panels (an AI
// one) leaves them there.
void ForgetSodSpBattlePanels();
// Whether SoD_SP's queue can be compared in the image's battle. It gathers 84 moves of 84 rounds into an array of its
// stack it never clears: with fewer moves (one stack left, without a move in some round) it reads what lay there.
bool SodSpQueueDefined(void* imageCombatManager);
#else  // h3_difftest: no HD Mod in the process, Asked() is never set
inline void HdDraws(bool) {}
inline void MakeStartPictures() {}
inline std::string SodSpArchive() { return {}; }
inline bool LoadSodSpBattleSprites() { return false; }
inline void OpenSodSpBattlePanels() {}
inline void ForgetSodSpBattlePanels() {}
inline bool SodSpQueueDefined(void*) { return true; }
#endif

// The process's stand copy: its size and depth, for the output.
std::string StandName();

}  // namespace hdpicture

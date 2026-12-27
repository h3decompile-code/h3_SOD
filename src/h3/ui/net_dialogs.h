#pragma once
// The network game's dialogs (homm3-decomp remote.cpp / remotedlg.h; GOG addresses):
//   CAnimatedDlg (0x78, a CTextDialog with a creature's animation under the text): constructor 0x554a50, destructor
//   0x554ab0, setup 0x554b10 (slot 13), calcSpriteDimensions 0x554b30, calcDimensions 0x554c30 (slot 12), drawSprite
//   0x554cf0, handleMessage 0x554d90 (slot 3), tickAnimation 0x554e10, drawWindow 0x554e90 (slot 5);
//   the waits over it: waitForReadyToPlayMsg 0x554f10 (CWaitForReadyPlayersDlg's constructor, allPlayersReady and wait
//   inlined), CLevelPickWaitDlg (constructor 0x556ab0, waitForLevels 0x556ba0), CWaitForRemoteBattleDlg (constructor
//   0x556f20, wait 0x557090); their message loops' network part is h3/net/net_game's (WaitForReadyPlayersHandle,
//   LevelPickWaitHandle, RemoteBattleWaitHandle);
//   CGameTransferSmack (the save transfer's Smacker video 0x3f with its percentage): constructor 0x557410, destructor
//   0x557430, setup 0x557460, start 0x557480, setPercentage 0x5574b0, stop 0x5575e0, saveScreen 0x557600,
//   restoreScreen 0x5576b0 (CSaveScreen's save 0x557350 / restore 0x557390 inlined); CGameTransferDlg (constructor
//   0x557720, calcDimensions 0x557790).
// Diff-tested by Diff_NetDialogs.
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "h3/core/random.h"
#include "h3/net/net_game.h"
#include "h3/ui/bitmap16.h"
#include "h3/ui/dialog.h"

namespace h3::ui {

// What the dialogs read from the game.
struct NetDialogWorld {
    std::function<const char*(int)> general;            // g_generalText->GetText
    const std::vector<std::string>* creatureSprites = nullptr;  // akCreatureTypeTraits[c].m_sprite_name
    Random* rng = nullptr;                               // sRand / sRandom (the game's rand)
    int32_t* randomSeed = nullptr;                       // g_randomSeed (sRand stores the seed); null: not kept
    int localPlayer = 0;                                 // game::getLocalPlayerGamePos (the palette)
    res::Font* mediumFont = nullptr;                     // g_mediumFont
    std::function<void()> pollSound;                     // pollSound GOG 0x4f8380 (the host's)
    // The session (the network part of the waits' loops); null: the loops are a test's.
    net::NetGameState* net = nullptr;
    net::NetGameHost* netHost = nullptr;
};

class AnimatedDialog : public TextDialog {
public:
    AnimatedDialog(Ui& ui, NetDialogWorld& world);
    ~AnimatedDialog() override;
    // setup(text, font, spriteName, seq) (slot 13): CTextDialog::setup with the name and sequence kept.
    bool SetupAnimated(const char* text, res::Font* font, const char* spriteName, int seq);
    void CalcDims(const char* text, res::Font& font, int& x, int& y, int& w, int& h) override;
    int HandleMessage(Message& msg) override;
    void DrawWindow(bool update, int lowId, int highId) override;
    void TickAnimation();
    void NextFrame(uint32_t now);
    static constexpr int kFrameMs = 200;
    void DrawSprite();
    void CalcSpriteDimensions(const res::Def& sprite, int& maxWidth, int& maxHeight, int& minY) const;

    NetDialogWorld& world;
    uint32_t lastTick = 0;            // +0x58
    int spriteX = 0, spriteY = 0;     // +0x5c, +0x60
    int spriteFrame = 0;              // +0x64
    int seq = 0;                      // +0x68
    std::string spriteName;           // +0x6c
    uint8_t palUpdated = 0;           // +0x70
    res::Def* sprite = nullptr;       // +0x74
};

// The waits: each step after the animation's tick and pollSound runs the network part (h3/net); 1 ends the dialog
// (exitDialog). NetStep is virtual for the tests (the loops' network part is Diff_NetGame's).
class WaitForReadyPlayersDialog : public AnimatedDialog {
public:
    WaitForReadyPlayersDialog(Ui& ui, NetDialogWorld& world);  // the constructor (inlined into waitForReadyToPlayMsg)
    void Wait();                                               // wait (inlined)
    int HandleMessage(Message& msg) override;                  // GOG 0x555190
    virtual int NetStep();
    net::WaitForReadyPlayers state;
};
class LevelPickWaitDialog : public AnimatedDialog {
public:
    LevelPickWaitDialog(Ui& ui, NetDialogWorld& world);  // GOG 0x556ab0
    void WaitForLevels(int fromWho);                     // GOG 0x556ba0
    int HandleMessage(Message& msg) override;            // GOG 0x556c20
    virtual int NetStep();
    net::LevelPickWait state;
};
class RemoteBattleWaitDialog : public AnimatedDialog {
public:
    RemoteBattleWaitDialog(Ui& ui, NetDialogWorld& world);  // GOG 0x556f20
    void Wait(int playerPos);                               // GOG 0x557090
    int HandleMessage(Message& msg) override;               // GOG 0x5570f0
    virtual int NetStep();
    net::RemoteBattleWait state;
};

// waitForReadyToPlayMsg GOG 0x554f10: nothing when every human seat is ready, else the wait (the host tells everyone
// when all are).
void WaitForReadyToPlayMsg(Ui& ui, NetDialogWorld& world);
void WaitForReadyToPlayMsg(WaitForReadyPlayersDialog& dialog);

// The transfer video's calls (smackmgr.cpp: openSmackerVideo GOG 0x598af0, gotoSmackerFrame GOG 0x5990a0,
// SmackManager::drawSmackerFrame GOG 0x598e80, closeSmacker GOG 0x599050): h3/av's VideoPlayer in the game.
class TransferVideo {
public:
    virtual ~TransferVideo() = default;
    virtual void Open(int id, int x, int y, int w, int h, int loop, bool autoDraw, bool advance) = 0;
    virtual void Goto(uint32_t frame) = 0;
    virtual void DrawFrame() = 0;
    virtual void Close() = 0;
};

class GameTransferSmack {
public:
    GameTransferSmack(Ui& ui, NetDialogWorld& world, TransferVideo& video);  // GOG 0x557410
    ~GameTransferSmack();                                                      // GOG 0x557430
    void Setup(int x, int y, uint8_t sending, uint8_t drawText);              // GOG 0x557460
    void Start();                                                              // GOG 0x557480
    void SetPercentage(float pct);                                             // GOG 0x5574b0
    void Stop();                                                               // GOG 0x5575e0
    void SaveScreen();                                                         // GOG 0x557600
    void RestoreScreen();                                                      // GOG 0x5576b0

    Ui& ui;
    NetDialogWorld& world;
    TransferVideo& video;
    int x = 0, y = 0;         // +0x00, +0x04
    int lastFrame = -1;       // +0x08
    uint8_t started = 0;      // +0x0c
    uint8_t sending = 0;      // +0x0d
    uint8_t drawText = 1;     // +0x0e
    // m_saveScreen (+0x10): CSaveScreen(160, 160) made on the first save.
    struct Saved {
        Bitmap16 bitmap{160, 160};
        bool saved = false;
        int x = 0, y = 0;
    };
    std::unique_ptr<Saved> saveScreen;
};

class GameTransferDialog : public TextDialog {
public:
    GameTransferDialog(Ui& ui, NetDialogWorld& world, TransferVideo& video, uint8_t sending);  // GOG 0x557720
    void CalcDims(const char* text, res::Font& font, int& x, int& y, int& w, int& h) override;  // GOG 0x557790
    GameTransferSmack smack;  // +0x58
    uint8_t sending = 0;      // +0x6c
};

}  // namespace h3::ui

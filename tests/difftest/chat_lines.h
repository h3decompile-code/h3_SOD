#pragma once
// HD.TE's chat in the town for the screens' tests: the same random lines in the image's chat manager and in ours, the
// keys of the chat field, and the lines both sides send (::sendChat recorded).
#include <cstring>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "difftest/ref_image.h"
#include "difftest/screen_stand.h"
#include "h3/mod/options.h"
#include "h3/ui/advmap/adv_chat.h"

namespace chatstand {
constexpr uistand::GogAddr kSendChat = 0x5547c0, kChatMan = 0x69d7b0, kSetMaxLines = 0x5540d0, kAddChat = 0x553840;
constexpr size_t kChatManSize = 0x48, kRecordSize = 0x88, kLineSize = 127;
constexpr int kMaxLines = 20;

inline std::vector<std::string>*& RefSent() {
    static std::vector<std::string>* sent = nullptr;
    return sent;
}
inline void __fastcall RecordSendChat(const char* text, int toWho) {
    if (RefSent()) RefSent()->push_back(std::string(text ? text : "") + " to " + std::to_string(toWho));
}

class Lines {
public:
    explicit Lines(scrstand::Screens& s) : s_(s) {
        RefSent() = &refSent;
        s.st.Patch(kSendChat, uistand::Jump(kSendChat, reinterpret_cast<const void*>(&RecordSendChat)));
        std::memcpy(saved_, Manager(), sizeof saved_);
        host_.time = [] { return uistand::ClockTime(); };
        host_.samplePlaying = [](uint32_t) { return false; };
        host_.memorySample = [](int) { return 0u; };
        host_.turnClose = [](uint32_t) { return false; };
        host_.displayBlocked = [] { return false; };
        s.world.sendChat = [this](const char* text, int toWho) {
            mySent.push_back(std::string(text ? text : "") + " to " + std::to_string(toWho));
        };
    }
    ~Lines() {
        std::memcpy(Manager(), saved_, sizeof saved_);
        s_.world.chat = nullptr, s_.world.chatHost = nullptr, s_.world.sendChat = nullptr;
        RefSent() = nullptr;
    }
    Lines(const Lines&) = delete;
    Lines& operator=(const Lines&) = delete;

    // Both managers anew with `lines` random lines. (The times the lines were added are the clock's now.)
    void Fill(std::mt19937& r, int lines) {
        uint8_t* man = Manager();
        std::memset(man, 0, kChatManSize);
        const int position = -1;
        std::memcpy(man + 0x1c, &kMaxLines, 4);
        std::memcpy(man + 0x20, &position, 4);
        man[0x14] = 1;
        ref::CallThis<void>(kSetMaxLines, static_cast<void*>(man), kMaxLines);
        void *records, *buffer;
        std::memcpy(&records, man, 4);
        std::memcpy(&buffer, man + 0xc, 4);
        std::memset(records, 0, kMaxLines * kRecordSize);
        std::memset(buffer, 0, kMaxLines * kLineSize);
        mine_ = std::make_unique<h3::ui::advmap::ChatManager>(kMaxLines);
        for (int k = 0; k < lines; ++k) {
            std::string t;
            for (int i = 1 + int(r() % 90); i > 0; --i) t += char(r() % 7 == 0 ? ' ' : 'a' + r() % 26);
            ref::CallCdecl<void>(kAddChat, static_cast<void*>(man), "%s", t.c_str());
            mine_->AddChat(t, host_);
        }
        s_.world.chat = mine_.get();
        s_.world.chatHost = &host_;
        refSent.clear(), mySent.clear();
    }
    // Keys of a chat field: Tab, letters, the mouse over the town in between, Enter or Escape.
    void PostKeys(std::mt19937& r) {
        using namespace h3::ui;
        const auto key = [&](int code) {
            Message m;
            m.id = kMsgKeyDown;
            m.codeX = code;
            s_.Post(m);
            m.id = kMsgKeyUp;
            s_.Post(m);
        };
        key(kKeyTab);
        for (int k = 1 + int(r() % 12); k > 0; --k) {
            if (r() % 3 == 0) {
                Message m;
                m.id = kMsgMouseMove;
                m.codeX = m.mouseX = int(r() % 800), m.codeY = m.mouseY = int(r() % 600);
                s_.Post(m);
            } else {
                key(r() % 6 == 0 ? 0x39 : 'a' + int(r() % 26));
            }
        }
        key(r() % 3 ? int(kKeyEnter) : int(kKeyEscape));
    }
    std::vector<std::string> refSent, mySent;

private:
    static uint8_t* Manager() { return reinterpret_cast<uint8_t*>(uintptr_t(kChatMan)); }
    scrstand::Screens& s_;
    h3::ui::advmap::ChatHost host_;
    std::unique_ptr<h3::ui::advmap::ChatManager> mine_;
    uint8_t saved_[kChatManSize] = {};
};
}  // namespace chatstand

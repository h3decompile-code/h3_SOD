#pragma once
// oor-recheck (town-ai, re/notes/oor-recheck-town-ai.md): genrltxt.txt with every line empty on both sides, as an
// edited LOD gives it. The image's resource (g_generalText, GOG 0x6a5d5c) keeps its identity: only the line pointers of
// its vector (+0x20 begin, +0x24 end) are pointed at empty strings of our own (a writable zeroed buffer, two bytes per
// line, kept for the process: the image may hold a line's pointer past the scope). An earlier version pointed
// g_generalText at a copy of the resource: an object built during a blanked computer turn kept that pointer and the
// image's heap broke later (a fault at 0x6214b6). Ours swaps the same count of "" lines into the database's General
// file and the stands' own std::string copies. A text formatted from such a line is an empty string without a buffer:
// VC6's c_str gives the "" literal there (the `test R,R; jne; mov R,63A608h` arms). Put back by the destructor.
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "difftest/ref_image.h"
#include "difftest/ui_stand.h"
#include "h3/game/artifacts.h"
#include "h3/game/texts.h"

namespace blanktext {

class BlankGeneralText {
public:
    static constexpr uistand::GogAddr kGeneralText = 0x6a5d5c;  // const TTextResource* g_generalText (GOG)

    // copies: the stands' own std::string copies of genrltxt.txt's lines (VisitTexts::general, nmtest::Stand::general),
    // blanked as well.
    BlankGeneralText(h3::game::GameTexts& texts, bool enable, std::vector<std::vector<std::string>*> copies = {}) {
        if (!enable) return;
        const uint8_t* res = reinterpret_cast<const uint8_t*>(uintptr_t(*reinterpret_cast<uint32_t*>(uintptr_t(kGeneralText))));
        if (!res) return;
        uint32_t begin, end;
        std::memcpy(&begin, res + 0x20, 4);
        std::memcpy(&end, res + 0x24, 4);
        lines_ = reinterpret_cast<uint32_t*>(uintptr_t(begin));
        const size_t count = (end - begin) / 4;
        savedLines_.assign(lines_, lines_ + count);
        static std::vector<std::unique_ptr<char[]>> blanks;  // never freed: the image may keep a line's pointer
        blanks.push_back(std::make_unique<char[]>(count * 2 + 2));
        std::memset(blanks.back().get(), 0, count * 2 + 2);
        for (size_t i = 0; i < count; ++i) lines_[i] = uint32_t(uintptr_t(blanks.back().get() + 2 * i));
        ResetLevelStrings();  // the spellbook's level labels are taken again from the blank lines
        // TextLine reads the lines vector, or the resource's own text while the vector is empty (the stands that keep
        // only the resource): the "" lines then go into the empty vector and the destructor empties it again.
        h3::game::TextFileSlot& file = texts.File(h3::game::TextFileId::General);
        ours_ = &file.lines;
        ourLines_.assign(!ours_->empty() ? ours_->size() : file.res ? file.res->text.Count() : count, "");
        std::swap(*ours_, ourLines_);
        for (std::vector<std::string>* c : copies) {
            copies_.push_back({c, std::vector<std::string>(c->size())});
            std::swap(*c, copies_.back().second);
        }
        on_ = true;
    }
    ~BlankGeneralText() {
        if (!on_) return;
        std::copy(savedLines_.begin(), savedLines_.end(), lines_);
        ResetLevelStrings();
        std::swap(*ours_, ourLines_);
        for (auto& c : copies_) std::swap(*c.first, c.second);
    }
    BlankGeneralText(const BlankGeneralText&) = delete;
    BlankGeneralText& operator=(const BlankGeneralText&) = delete;
    bool On() const { return on_; }

private:
    // getLevelString's function-local static (GOG: five label pointers at 0x6a34f8 into genrltxt.txt's lines 173..177,
    // built once under bit 0 of the guard 0x6a34dc): in a game the lines never change after loading, so the labels
    // are the (empty) lines of an edited LOD; here the lines change under the image, so the guard is cleared and the
    // next spellbook takes the lines as they are then.
    static void ResetLevelStrings() {
        uint8_t& guard = *reinterpret_cast<uint8_t*>(uintptr_t(uistand::ImageAddress(0x6a34dc)));
        guard = uint8_t(guard & ~1u);
    }

    bool on_ = false;
    uint32_t* lines_ = nullptr;
    std::vector<uint32_t> savedLines_;
    std::vector<const char*> ourLines_;
    std::vector<const char*>* ours_ = nullptr;
    std::vector<std::pair<std::vector<std::string>*, std::vector<std::string>>> copies_;
};

// oor-close-hero (re/notes/oor-close-hero.md): ARTRAITS.TXT descriptions emptied on both sides, as an edited LOD gives
// them. For each artifact `blank(id)` picks, our record's description is cleared and the image's record
// (akArtifactTraits, GOG pointer 0x660b68: 0x20 bytes each, the description's char* at +0x10) points at it. Put back by
// the destructor (the image's pointer only where ours is still there).
class BlankArtifactDescriptions {
public:
    static constexpr uistand::GogAddr kArtifactsPtr = 0x660b68;

    template <class Pick>
    BlankArtifactDescriptions(std::vector<h3::game::ArtifactInfo>& ours, bool enable, Pick blank) : ours_(ours) {
        if (!enable) return;
        uint8_t* table = reinterpret_cast<uint8_t*>(uintptr_t(*reinterpret_cast<uint32_t*>(uintptr_t(kArtifactsPtr))));
        if (!table) return;
        for (size_t id = 0; id < ours.size(); ++id) {
            if (!blank(int(id))) continue;
            uint32_t* at = reinterpret_cast<uint32_t*>(table + id * 0x20 + 0x10);
            saved_.push_back({id, ours[id].description, *at});
            ours[id].description.clear();
            *at = uint32_t(uintptr_t(ours[id].description.c_str()));
            written_.push_back(at);
        }
        on_ = !saved_.empty();
    }
    ~BlankArtifactDescriptions() {
        for (size_t i = 0; i < saved_.size(); ++i) {
            const uint32_t mine = uint32_t(uintptr_t(ours_[saved_[i].id].description.c_str()));
            if (*written_[i] == mine) *written_[i] = saved_[i].pointer;
            ours_[saved_[i].id].description = saved_[i].text;
        }
    }
    BlankArtifactDescriptions(const BlankArtifactDescriptions&) = delete;
    BlankArtifactDescriptions& operator=(const BlankArtifactDescriptions&) = delete;
    bool On() const { return on_; }

private:
    struct Saved {
        size_t id;
        std::string text;
        uint32_t pointer;
    };
    std::vector<h3::game::ArtifactInfo>& ours_;
    std::vector<Saved> saved_;
    std::vector<uint32_t*> written_;
    bool on_ = false;
};

}  // namespace blanktext

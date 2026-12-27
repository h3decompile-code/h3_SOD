#pragma once
// The seer huts' and quest guards' quests on the screens' stand (screen_stand.h), shared by Diff_MapQuestLogQuests and
// Diff_AdvWindow (the quest log button): random quests of the kinds the log names, the image's type_quest objects
// built by its createQuest 0x573240 and filled as h3/map/h3m_quests.h lays them out, the image's hut and guard
// vectors over records of ours, and our quest texts from our loaders.
#include <cstdint>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "difftest/screen_stand.h"
#include "h3/game/texts.h"
#include "h3/map/quest_texts.h"
#include "h3/ui/screens/quest_log.h"

namespace queststand {

// GOG addresses.
constexpr uistand::GogAddr kCreateQuest = 0x573240, kOperatorNew = 0x616ed2;
// NewfullMap (game+0x1fb70)'s VC6 vectors (allocator, begin, end, capacity): the seer huts (0x13 each) at +0x60, the
// quest guards (5 each) at +0x70.
constexpr uint32_t kHuts = 0x1fbd0, kGuards = 0x1fbe0;

inline int Between(std::mt19937& r, int lo, int hi) { return lo + int(r() % uint32_t(hi - lo + 1)); }
inline void Put32(uint8_t* p, uint32_t v) { std::memcpy(p, &v, 4); }

// A VC6 vector<int32_t> of the image (allocator byte, begin, end, capacity) at p, its storage from the image's
// operator new (the quest's destructor frees it).
inline void ImageVector(uint8_t* p, const std::vector<int32_t>& v) {
    uint8_t* data = nullptr;
    if (!v.empty()) {
        data = static_cast<uint8_t*>(ref::CallCdecl<void*>(kOperatorNew, uint32_t(4 * v.size())));
        std::memcpy(data, v.data(), 4 * v.size());
    }
    Put32(p + 4, uint32_t(uintptr_t(data)));
    Put32(p + 8, uint32_t(uintptr_t(data ? data + 4 * v.size() : nullptr)));
    Put32(p + 12, uint32_t(uintptr_t(data ? data + 4 * v.size() : nullptr)));
}

// The image's type_quest for ours (createQuest's object, the fields written as h3m_quests.h lays them out).
inline uint8_t* ImageQuest(const h3::map::Quest& q) {
    uint8_t* o = static_cast<uint8_t*>(ref::CallFast<void*>(kCreateQuest, q.type, int(q.seerHut)));
    if (!o) return nullptr;
    o[4] = q.seerHut;
    Put32(o + 0x38, uint32_t(q.textVariant));
    Put32(o + 0x3c, uint32_t(q.deadline));
    switch (q.type) {
    case 1:
    case 3:
        Put32(o + 0x40, q.value);
        if (q.type == 3) {
            Put32(o + 0x44, q.target);
            Put32(o + 0x48, q.defeatedBy);
        }
        break;
    case 2: std::memcpy(o + 0x40, q.primary.data(), 4); break;
    case 5: ImageVector(o + 0x40, q.artifacts); break;
    case 6:
        ImageVector(o + 0x40, q.creatureCounts);
        ImageVector(o + 0x50, q.creatureTypes);
        break;
    case 7: std::memcpy(o + 0x40, q.resources.data(), 28); break;
    case 4:  // the monster's identifier, its packed position, creature type and killer (setDefaultText's fields)
        Put32(o + 0x40, q.value);
        Put32(o + 0x44, q.target);
        Put32(o + 0x48, uint32_t(q.monster));
        Put32(o + 0x4c, uint32_t(q.killer));
        break;
    case 8:
    case 9: Put32(o + 0x40, q.value); break;  // loadFromMap: the file byte into the dword
    }
    return o;
}

// The image's quests freed (their virtual destructors: the texts and the vectors).
inline void FreeImageQuests(std::vector<uint8_t*>& quests) {
    for (uint8_t* q : quests)
        if (q) {
            void** vt = *reinterpret_cast<void***>(q);
            reinterpret_cast<void*(__thiscall*)(void*, int)>(vt[0])(q, 1);
        }
    quests.clear();
}

// A random quest of a kind the log draws (not 4: the monster's cell).
inline h3::map::Quest RandomQuest(std::mt19937& r, bool seerHut, const scrstand::Screens& s) {
    static const int kTypes[] = {1, 2, 3, 5, 6, 7, 8, 9};
    h3::map::Quest q;
    q.type = kTypes[r() % std::size(kTypes)];
    // The installed (Russian) guard columns give the skill quest's log line a second %s the guard does not pass (the
    // original reads the stack there; ours refuses): rarely.
    if (!seerHut && q.type == 2 && r() % 8 != 0) q.type = 7;
    q.seerHut = uint8_t(seerHut);
    q.textVariant = Between(r, 0, 2);
    q.deadline = r() % 3 == 0 ? Between(r, 1, 200) : -1;
    switch (q.type) {
    case 1: q.value = uint32_t(r() % 4 == 0 ? r() % 200 : 1 + r() % 30); break;
    case 2:
        for (uint8_t& p : q.primary) p = uint8_t(r() % 3 == 0 ? 0 : 1 + r() % 20);
        break;
    case 3:
        q.target = uint32_t(r() % h3::game::kHeroCount);
        q.value = q.target;
        q.defeatedBy = r() % 3 == 0 ? uint32_t(r() & 0xff) : 0;
        break;
    case 5:
        for (int k = Between(r, 1, 5); k > 0; --k) q.artifacts.push_back(7 + int32_t(r() % 134));
        break;
    case 6:
        for (int k = Between(r, 1, 5); k > 0; --k) {
            q.creatureTypes.push_back(scrstand::RealCreature(s.port, int(r() % 145)));
            q.creatureCounts.push_back(r() % 5 == 0 ? 1 : int32_t(1 + r() % 500));
        }
        break;
    case 7:
        for (int32_t& v : q.resources) v = r() % 3 == 0 ? 0 : int32_t(r() % 3 == 0 ? r() % 50000 : r() % 40);
        break;
    case 8: q.value = uint32_t(r() % h3::game::kHeroCount); break;
    case 9: q.value = uint32_t(r() % 8); break;
    }
    return q;
}

// Our quest texts (as newmap_stand's) and the context the quest texts read.
struct Texts {
    h3::map::QuestTexts texts;
    h3::map::QuestTextContext ctx;
    h3::ui::screens::QuestLogWorld log;
};
inline void MakeTexts(scrstand::Screens& s, Texts& q) {
    const h3::game::GameTexts& t = s.port.db.texts;
    q.texts.seerHut = &t.seerHut;
    if (const h3::res::TextFileResource* gen = t.File(h3::game::TextFileId::General).res)
        for (size_t i = 0; i < gen->text.Count(); ++i) q.texts.general.push_back(gen->text.Line(i));
    for (int k = 0; k < 4; ++k) q.texts.primarySkills[size_t(k)] = t.File(h3::game::TextFileId::PrimaryStatNames).lines[size_t(k)];
    for (int k = 0; k < 7; ++k) q.texts.resources[size_t(k)] = t.File(h3::game::TextFileId::ResourceNames).lines[size_t(k)];
    for (int k = 0; k < 8; ++k) q.texts.playerColors[size_t(k)] = t.File(h3::game::TextFileId::PlayerColors).lines[size_t(k)];
    {
        const std::vector<const char*>& arr = t.File(h3::game::TextFileId::ArrayText).lines;
        size_t at = 0;
        for (int b = 0; b < 11; ++b) at += size_t(h3::game::kArrayTextBlocks[b].count);
        for (int k = 0; k < 9; ++k) q.texts.directions[size_t(k)] = arr[at + size_t(k)];
    }
    q.ctx.texts = &q.texts;
    q.ctx.heroes = &s.game.heroes;
    q.ctx.artifacts = &s.port.db.artifacts;
    q.ctx.creatures = &s.port.db.creatures;
    q.log.quests = &q.ctx;
    q.log.seerNames = &t.seerHut.names;
}

// The image's seer names (TSeerHut::getName: [0x69fab8] is a vector<std::string>, the names VC6 strings of 16 bytes -
// allocator, pointer, length, capacity): ours, put back by the stand's Disarm. Keep the object alive while the image
// may read the names.
struct ImageSeerNames {
    std::vector<uint8_t> strings, vec;
    void Install(scrstand::Screens& s) {
        const std::vector<std::string>& names = s.port.db.texts.seerHut.names;
        strings.assign(16 * names.size(), 0);
        vec.assign(16, 0);
        for (size_t k = 0; k < names.size(); ++k) {
            uint8_t* e = strings.data() + 16 * k;
            Put32(e + 4, uint32_t(uintptr_t(names[k].c_str())));
            Put32(e + 8, uint32_t(names[k].size()));
            Put32(e + 12, uint32_t(names[k].size()));
        }
        Put32(vec.data() + 4, uint32_t(uintptr_t(strings.data())));
        Put32(vec.data() + 8, uint32_t(uintptr_t(strings.data() + strings.size())));
        Put32(vec.data() + 12, uint32_t(uintptr_t(strings.data() + strings.size())));
        s.st.SetGlobal(uistand::GogAddr(0x69fab8), uint32_t(uintptr_t(vec.data())));
    }
};

// The image's hut and guard vectors over records of ours (the quests the image's own: `imageQuests`, one per quest
// of ours, in order), the game's 32 bytes saved in `saved` for Restore.
struct ImageLists {
    std::vector<uint8_t*> imageQuests;
    std::vector<uint8_t> hutRecords, guardRecords;
    uint8_t saved[32] = {};
    uint8_t* game = nullptr;
    bool built = true;
    void Install(uint8_t* refGame, const h3::map::MapObjects& o) {
        game = refGame;
        built = true;
        imageQuests.clear();
        for (const h3::map::Quest& q : o.quests) {
            imageQuests.push_back(ImageQuest(q));
            built = built && imageQuests.back();
        }
        const size_t huts = o.seerHuts.size(), guards = o.questGuards.size();
        hutRecords.assign(huts * 0x13 + 1, 0);
        guardRecords.assign(guards * 5 + 1, 0);
        for (size_t k = 0; k < huts; ++k) {
            const h3::map::SeerHut& h = o.seerHuts[k];
            uint8_t* rec = hutRecords.data() + 0x13 * k;
            Put32(rec, h.quest < 0 ? 0u : uint32_t(uintptr_t(imageQuests[size_t(h.quest)])));
            rec[4] = h.visited;
            rec[0x11] = h.name;
        }
        for (size_t k = 0; k < guards; ++k) {
            const h3::map::QuestGuard& q = o.questGuards[k];
            uint8_t* rec = guardRecords.data() + 5 * k;
            Put32(rec, q.quest < 0 ? 0u : uint32_t(uintptr_t(imageQuests[size_t(q.quest)])));
            rec[4] = q.visited;
        }
        std::memcpy(saved, game + kHuts, 32);
        Put32(game + kHuts + 4, uint32_t(uintptr_t(hutRecords.data())));
        Put32(game + kHuts + 8, uint32_t(uintptr_t(hutRecords.data() + 0x13 * huts)));
        Put32(game + kHuts + 12, uint32_t(uintptr_t(hutRecords.data() + 0x13 * huts)));
        Put32(game + kGuards + 4, uint32_t(uintptr_t(guardRecords.data())));
        Put32(game + kGuards + 8, uint32_t(uintptr_t(guardRecords.data() + 5 * guards)));
        Put32(game + kGuards + 12, uint32_t(uintptr_t(guardRecords.data() + 5 * guards)));
        // An empty list is a VC6 vector without storage (NULL begin), as the game holds it.
        if (!huts) std::memset(game + kHuts + 4, 0, 12);
        if (!guards) std::memset(game + kGuards + 4, 0, 12);
    }
    void Restore() {
        if (!game) return;
        FreeImageQuests(imageQuests);
        std::memcpy(game + kHuts, saved, 32);
        game = nullptr;
    }
};

}  // namespace queststand

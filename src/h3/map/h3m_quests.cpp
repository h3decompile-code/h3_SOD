#include "h3/map/h3m_quests.h"

#include <cstring>

#include "h3/map/h3m_objects.h"
#include "h3/map/map_ids.h"
#include "h3/mod/sodsp_map.h"

namespace h3::map {

namespace {

// Bytes of a 32-bit stack slot: the reader's file-pointer argument, which the original reuses as the buffer of
// unchecked reads (a short read leaves the pointer's bytes or an earlier read's).
struct Slot4 {
    uint8_t b[4];
    explicit Slot4(uint32_t v) { std::memcpy(b, &v, 4); }
    uint32_t U32() const {
        uint32_t v;
        std::memcpy(&v, b, 4);
        return v;
    }
    uint16_t U16Lo() const { return uint16_t(b[0] | b[1] << 8); }
    int16_t I16Hi() const { return int16_t(b[2] | b[3] << 8); }
};

// A local of the original that receives a read without being initialized: the bytes no read has filled yet (in this
// call or an earlier loop iteration) are unknown stack garbage.
template <int N>
struct Uninit {
    uint8_t b[N] = {};
    uint32_t known = 0;  // bit i: b[i] was read
    void Read(MapFile& f) {
        const int r = f.Read(b, N);
        if (r > 0) known |= (1u << (r < N ? r : N)) - 1;
    }
    bool Known() const { return known == (1u << N) - 1; }
    uint32_t U16() const { return uint32_t(b[0] | b[1] << 8); }
};

// formatString 0x50c7f0 (0x50c4c0) with one string argument: vsprintf into the static buffer 0x69971c (0x698744), the
// result is the buffer up to its first '\0'. Only "%s" (once) and "%%" are modelled; false for any other conversion
// (the texts it gets here have one "%s").
bool FormatString(const std::string& fmt, const std::string& arg, std::string& out) {
    std::string r;
    bool used = false;
    for (const char* p = fmt.c_str(); *p; ++p) {
        if (*p != '%') {
            r += *p;
            continue;
        }
        ++p;
        if (*p == '%') {
            r += '%';
        } else if (*p == 's' && !used) {
            r += arg.c_str();
            used = true;
        } else {
            return false;
        }
    }
    out = r;
    return true;
}

// type_quest(seerHut) 0x56ce50 (0x56cb80): empty texts, +0x04 = seerHut, +0x38 = rand() % 3 (signed IDIV),
// deadline −1; then the class's own fields as createQuest and the RoE seer hut set them.
Quest NewQuest(int32_t type, bool seerHut, Random& rng) {
    Quest q;
    q.type = type;
    q.seerHut = seerHut ? 1 : 0;
    q.textVariant = rng.Next() % kQuestTextVariants;
    q.deadline = -1;
    if (type == kQuestBeHero) q.value = 0xFFFFFFFFu;
    return q;
}

// createQuest 0x573610 (0x573290): the type byte (zero-extended) 1..9 makes a quest, anything else none.
std::optional<Quest> CreateQuest(uint8_t type, bool seerHut, Random& rng) {
    if (type < kQuestExperience || type > kQuestBePlayer) return std::nullopt;
    return NewQuest(type, seerHut, rng);
}

// type_artifact_quest::setDefaultText 0x570320 (0x5700a0): the text column textVariant — the seer columns ([0x68325c]
// = 0x69f148) for a seer hut's quest, the guard columns ([0x683260] = 0x69e788) otherwise — strings 5·getType and
// 5·getType + 2 (25 and 27: seerhut.txt rows 22 and 24) as formats for getRequirementText 0x56f740 (0x56f4b0): the
// artifact names (+0x00 of the artifact table [0x660b68]) joined by joinTextList 0x56cc30 (0x56c960) — ", " between
// them and genrltxt line 142 before the last one; here there is always a single artifact, so it is just its name. The
// proposal and the completion text are set only when they are empty (the progress text is left as it is).
bool SetArtifactQuestText(Quest& q, const ObjectReadContext& ctx) {
    const game::SeerHutColumn& column = (q.seerHut ? ctx.seerHut->seer : ctx.seerHut->guard)[size_t(q.textVariant)];
    // An id outside the table (a negative RoE byte, GF-IO13-B2) reads a name pointer before it: unknown memory.
    if (q.artifacts[0] < 0 || size_t(q.artifacts[0]) >= ctx.artifacts->size()) return false;
    const std::string& names = (*ctx.artifacts)[size_t(q.artifacts[0])].name;
    constexpr int kFormats = kQuestTextsPerType * kQuestArtifacts;  // 25
    if (q.proposal.empty() && !FormatString(column[kFormats + kQuestTextProposal], names, q.proposal)) return false;
    if (q.completion.empty() && !FormatString(column[kFormats + kQuestTextCompletion], names, q.completion)) return false;
    return true;
}

// type_quest::loadFromMap GOG 0x56ce50 (every class's loadFromMap ends in it): u32 deadline (into its file argument's
// slot), then three readLengthPrefixedString. 0 or kNotReproduced.
int LoadQuestFromMapBase(MapFile& f, Quest& q, const ObjectReadContext& ctx) {
    Slot4 a8{ctx.filePointer};
    f.Read(a8.b, 4);
    q.deadline = int32_t(a8.U32());
    if (!ReadLengthPrefixedString(f, q.proposal) || !ReadLengthPrefixedString(f, q.progress) ||
        !ReadLengthPrefixedString(f, q.completion))
        return kNotReproduced;
    return 0;
}

// type_experience_quest::loadFromMap GOG 0x56edf0 (the defeat-hero and monster quests' vtables share the function):
// u32 into its file argument's slot, stored at +0x40.
int LoadExperienceQuestFromMap(MapFile& f, Quest& q, const ObjectReadContext& ctx) {
    Slot4 a8{ctx.filePointer};
    f.Read(a8.b, 4);
    q.value = a8.U32();
    return LoadQuestFromMapBase(f, q, ctx);
}

// type_skill_quest::loadFromMap GOG 0x56de90: 4 bytes straight into +0x40 (cleared by createQuest).
int LoadSkillQuestFromMap(MapFile& f, Quest& q, const ObjectReadContext& ctx) {
    f.Read(q.primary.data(), game::kPrimarySkillCount);
    return LoadQuestFromMapBase(f, q, ctx);
}

// g_game->m_artifactDisabled[a] = 1 with no bound (game+0x4e2b4). GF-IO13-B2: outside 0..143 the byte lands on the
// game's fields around it - m_artifactUsed (-144..-1), the hero pool and owners below, the visit flags and keymaster
// bytes above (up to 199) - through GameTailByte; the sign vector's allocator byte (200) is read by nothing. false: a
// field the context does not give, the vectors' pointers past it, or the heroes below (refused).
bool BanQuestArtifact(int32_t a, const ObjectReadContext& ctx) {
    if (a >= 0 && a < game::kArtifactCount) {
        (*ctx.artifactBanned)[size_t(a)] = 1;
        return true;
    }
    if (!ctx.scenario) return false;
    constexpr int64_t kArtifactDisabled = 0x4e2b4;  // game+
    bool discard = false;
    uint8_t* p = GameTailByte(*ctx.scenario, ctx.tail, kArtifactDisabled + a, &discard);
    if (p) *p = 1;
    return p || discard;
}

// type_artifact_quest::loadFromMap GOG 0x56fea0: u8 count, then i16 artifacts; each one is banned
// (artifactBanned[a] := 1, BanQuestArtifact).
int LoadArtifactQuestFromMap(MapFile& f, Quest& q, const ObjectReadContext& ctx) {
    Uninit<1> n;
    n.Read(f);
    if (!n.Known()) return kNotReproduced;
    Uninit<2> art;
    for (int k = 0; k < n.b[0]; ++k) {
        art.Read(f);
        if (!art.Known()) return kNotReproduced;
        const int32_t a = int16_t(art.U16());
        q.artifacts.push_back(a);
        if (!BanQuestArtifact(a, ctx)) return kNotReproduced;
    }
    return LoadQuestFromMapBase(f, q, ctx);
}

// type_creature_quest::loadFromMap GOG 0x571070: u8 count, then {u16 type, u16 count}: counts to +0x40, types to
// +0x50.
int LoadCreatureQuestFromMap(MapFile& f, Quest& q, const ObjectReadContext& ctx) {
    Uninit<1> n;
    n.Read(f);
    if (!n.Known()) return kNotReproduced;
    Uninit<2> type, count;
    for (int k = 0; k < n.b[0]; ++k) {
        type.Read(f);
        count.Read(f);
        if (!type.Known() || !count.Known()) return kNotReproduced;
        q.creatureCounts.push_back(int32_t(count.U16()));
        q.creatureTypes.push_back(int32_t(type.U16()));
    }
    return LoadQuestFromMapBase(f, q, ctx);
}

// type_resource_quest::loadFromMap GOG 0x571bb0: 28 bytes straight into +0x40 (cleared by createQuest).
int LoadResourceQuestFromMap(MapFile& f, Quest& q, const ObjectReadContext& ctx) {
    f.Read(q.resources.data(), game::kResourceCount * int(sizeof(int32_t)));
    return LoadQuestFromMapBase(f, q, ctx);
}

// type_be_hero_quest::loadFromMap GOG 0x572230 (type_belong_to_player_quest's vtable shares the function): u8 into
// the low byte of its file argument's slot.
int LoadBeHeroQuestFromMap(MapFile& f, Quest& q, const ObjectReadContext& ctx) {
    Slot4 a8{ctx.filePointer};
    f.Read(a8.b, 1);
    q.value = a8.b[kBottomByte];
    return LoadQuestFromMapBase(f, q, ctx);
}

// The quest's loadFromMap (vtable +0x30). 0 or kNotReproduced.
int LoadQuest(MapFile& f, Quest& q, const ObjectReadContext& ctx) {
    switch (q.type) {
    case kQuestExperience:
    case kQuestDefeatHero:
    case kQuestDefeatMonster: return LoadExperienceQuestFromMap(f, q, ctx);
    case kQuestPrimarySkills: return LoadSkillQuestFromMap(f, q, ctx);
    case kQuestArtifacts: return LoadArtifactQuestFromMap(f, q, ctx);
    case kQuestCreatures: return LoadCreatureQuestFromMap(f, q, ctx);
    case kQuestResources: return LoadResourceQuestFromMap(f, q, ctx);
    case kQuestBeHero:
    case kQuestBePlayer: return LoadBeHeroQuestFromMap(f, q, ctx);
    default: return LoadQuestFromMapBase(f, q, ctx);
    }
}

// TSeerHut::read GOG 0x574610 (ENG 0x5749e0, RUS 0x574660); `huts` are the huts read so far (for the name choice). 0 or kNotReproduced.
int ReadSeerHut(MapFile& f, SeerHut& hut, std::optional<Quest>& quest, const std::vector<SeerHut>& huts,
                const ObjectReadContext& ctx) {
    Slot4 a8{ctx.filePointer};
    if (ctx.version == kVersionRoE) {  // the global version
        // An artifact quest made in place (not by createQuest): rand() % 3 first, then u8 artifact (0xFF: no quest).
        const int32_t variant = ctx.rng->Next() % kQuestTextVariants;  // rng: GOG 0x574647
        f.Read(&a8.b[kTopByte], 1);
        const int32_t art = int8_t(a8.b[kTopByte]);
        if (art != -1) {
            Quest q = NewQuest(kQuestArtifacts, true, *ctx.rng);
            q.artifacts.push_back(art);
            q.textVariant = variant;
            if (!BanQuestArtifact(art, ctx)) return kNotReproduced;  // a negative byte: m_artifactUsed (its text refused)
            if (!SetArtifactQuestText(q, ctx)) return kNotReproduced;
            quest = std::move(q);
        }
    } else {
        f.Read(&a8.b[kBottomByte], 1);
        quest = CreateQuest(a8.b[kBottomByte], true, *ctx.rng);
        if (quest) {
            const int r = LoadQuest(f, *quest, ctx);
            if (r != 0) return r;
        }
    }
    f.Read(&a8.b[kBottomByte], 1);
    hut.rewardType = a8.b[kBottomByte];
    switch (hut.rewardType) {
    case kRewardExperience:
    case kRewardSpellPoints:  // u32
        f.Read(a8.b, 4);
        hut.reward = int32_t(a8.U32());
        break;
    case kRewardMorale:
    case kRewardLuck:  // u8 into the low byte
        f.Read(&a8.b[kBottomByte], 1);
        hut.reward = int32_t((uint32_t(hut.reward) & ~0xFFu) | a8.b[kBottomByte]);
        break;
    case kRewardResource:  // i8 type, u32 amount
        f.Read(&a8.b[kTopByte], 1);
        hut.reward = int8_t(a8.b[kTopByte]);
        f.Read(a8.b, 4);
        hut.reward2 = int32_t(a8.U32());
        break;
    case kRewardPrimarySkill:  // i8 skill, u8 amount into the low byte of +0x0D
        f.Read(&a8.b[kTopByte], 1);
        hut.reward = int8_t(a8.b[kTopByte]);
        f.Read(&a8.b[kBottomByte], 1);
        hut.reward2 = int32_t((uint32_t(hut.reward2) & ~0xFFu) | a8.b[kBottomByte]);
        break;
    case kRewardSecondarySkill:  // i8 skill, i8 level
        f.Read(&a8.b[kTopByte], 1);
        hut.reward = int8_t(a8.b[kTopByte]);
        f.Read(&a8.b[kTopByte], 1);
        hut.reward2 = int8_t(a8.b[kTopByte]);
        break;
    case kRewardArtifact:  // global RoE u8, otherwise i16
        if (ctx.version == kVersionRoE) {
            f.Read(&a8.b[kBottomByte], 1);
            hut.reward = a8.b[kBottomByte];
        } else {
            f.Read(&a8.b[kHighWord], 2);
            hut.reward = a8.I16Hi();
        }
        break;
    case kRewardSpell:  // u8
        f.Read(&a8.b[kBottomByte], 1);
        hut.reward = a8.b[kBottomByte];
        break;
    case kRewardCreature:  // global RoE u8, otherwise i16 type; u16 count into the low word of +0x0D
        if (ctx.version == kVersionRoE) {
            f.Read(&a8.b[kBottomByte], 1);
            hut.reward = a8.b[kBottomByte];
        } else {
            f.Read(&a8.b[kHighWord], 2);
            hut.reward = a8.I16Hi();
        }
        f.Read(a8.b, 2);
        hut.reward2 = int32_t((uint32_t(hut.reward2) & 0xFFFF0000u) | a8.U16Lo());
        break;
    default: break;  // 0 (none), 11..255: nothing
    }
    uint8_t pad[2];
    f.Read(pad, 2);

    // The seer's name: N = the number of seer names; the names of the huts read so far are taken; then the
    // (rand() % (N − huts))-th free name (unsigned remainder), N if there is none.
    const uint32_t n = uint32_t(ctx.seerHut->names.size());
    std::vector<uint8_t> free(n, 1);
    uint32_t taken = uint32_t(huts.size());
    if (mod::SodSpLoaded() && mod::SodSpSeerBlock(huts.size())) {
        // SoD_SP's LoHooks 0x574d5c / 0x574df2: the names of huts B-1 .. B+m-2 taken (MOVZX), the divisor N - m.
        const size_t block = huts.size() / mod::kSodSpSeerBlock * mod::kSodSpSeerBlock;
        taken = uint32_t(huts.size() % mod::kSodSpSeerBlock);
        for (size_t j = 0; j < taken; ++j) {
            const uint32_t k = huts[block - 1 + j].name;
            if (k >= n) return kNotReproduced;  // past the name table
            free[k] = 0;
        }
        if (n == taken) return kNotReproduced;  // div by 0 (a wrapped divisor N < m below draws as the original)
    } else {
        if (huts.size() >= n) return kNotReproduced;  // rand() % 0; more huts than names cannot be reached without it
        for (const SeerHut& h : huts) {
            const int32_t k = int8_t(h.name);  // MOVSX: a name >= 128 indexes before the buffer
            if (k < 0 || uint32_t(k) >= n) return kNotReproduced;
            free[size_t(k)] = 0;
        }
    }
    int32_t r = int32_t(uint32_t(ctx.rng->Next()) % (n - taken));  // rng: GOG 0x574a1d
    uint32_t i = 0;
    for (; i < n; ++i)
        if (free[i] && --r < 0) break;
    hut.name = uint8_t(i);
    return 0;
}

}  // namespace

int ReadSeerHutObject(MapFile& f, MapObject& o, MapObjects& s, const ObjectReadContext& ctx) {
    SeerHut hut;
    std::optional<Quest> quest;
    const int r = ReadSeerHut(f, hut, quest, s.seerHuts, ctx);
    if (r != 0) return r;
    if (quest) hut.quest = int32_t(s.quests.size());
    s.seerHuts.push_back(hut);
    o.setup = uint32_t(s.seerHuts.size() - 1);
    if (quest) s.quests.push_back(std::move(*quest));
    return 0;
}

// TQuestGuard::read 0x5738b0 (0x573530): u8 quest type into the low byte of its file argument's slot, createQuest(type,
// false), loadFromMap.
int ReadQuestGuardObject(MapFile& f, MapObject& o, MapObjects& s, const ObjectReadContext& ctx) {
    QuestGuard g;
    Slot4 a8{ctx.filePointer};
    f.Read(&a8.b[kBottomByte], 1);
    std::optional<Quest> quest = CreateQuest(a8.b[kBottomByte], false, *ctx.rng);
    if (quest) {
        const int r = LoadQuest(f, *quest, ctx);
        if (r != 0) return r;
        g.quest = int32_t(s.quests.size());
    }
    s.questGuards.push_back(g);
    o.setup = uint32_t(s.questGuards.size() - 1);
    if (quest) s.quests.push_back(std::move(*quest));
    return 0;
}

// type_quest::~type_quest GOG 0x56cc10.
Quest::~Quest() = default;

// questType GOG 0x56e3d0, GOG 0x56ebc0, GOG 0x5721f0, GOG 0x572810 (and the other classes').
int32_t QuestType(const Quest& q) { return q.type; }

}  // namespace h3::map

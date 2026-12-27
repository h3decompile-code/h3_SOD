#include "h3/game/adventure_data.h"

#include <cstring>
#include <utility>

#include "h3/core/crt.h"
#include "h3/mod/options.h"

namespace h3::game {

namespace {
bool ReadI32(const res::ExeImage& exe, uint32_t va, int32_t& v) {
    const uint8_t* p = exe.At(va, 4);
    if (p) std::memcpy(&v, p, 4);
    return p != nullptr;
}
constexpr int kNagaBank = 5;  // the creature bank index of the Naga Bank
constexpr int kSulfur = content::Raw(content::Resource::Sulfur), kGems = content::Raw(content::Resource::Gems);
}  // namespace

bool LoadCreatureBankTable(const res::ExeImage& exe, const CreatureBankExeData& data, const res::TextTable& crbanks,
                           std::vector<CreatureBankSetup>& out) {
    if (crbanks.Rows() < 46) return false;
    // Inlined here: ResourceManager::GetSpreadsheet GOG 0x55c0a0 (crbanks.txt is loaded by the caller, LoadTextTable, and passed in)
    std::vector<CreatureBankSetup> t(kCreatureBankCount);
    for (int b = 0; b < kCreatureBankCount; ++b) {
        int32_t guards[kBankGuardTypes], reward;
        for (int k = 0; k < kBankGuardTypes; ++k)
            if (!ReadI32(exe, data.guardTypes + uint32_t(20 * b + 4 * k), guards[k])) return false;
        if (!ReadI32(exe, data.rewardTypes + uint32_t(4 * b), reward)) return false;
        const size_t first = size_t(2 + 4 * b);
        if (crbanks.Columns(first) < 26) return false;
        t[b].name = crbanks.Cell(first, 0);
        for (int l = 0; l < kBankLevelCount; ++l) {
            const size_t row = first + size_t(l);
            if (crbanks.Columns(row) < 26) return false;
            auto num = [&](size_t col) { return Atoi(crbanks.Cell(row, col)); };
            CreatureBankState& s = t[b].states[l];
            for (int k = 0; k < kArmySlotCount; ++k) {  // armyGroup::initialize 0x44a7d0
                s.guardType[k] = -1;
                s.guardCount[k] = 0;
            }
            for (int k = 0; k < kBankGuardTypes && guards[k] != -1; ++k) s.guardType[k] = guards[k];
            s.rewardType = reward;
            s.chance = uint8_t(num(2));
            s.guardCount[0] = num(3);
            s.upgradeChance = uint8_t(num(5));
            for (int j = 0; j < 3; ++j) {
                s.guardCount[1 + j] = num(6 + 2 * size_t(j));
                if (s.guardCount[1 + j] == 0) s.guardType[1 + j] = -1;
            }
            for (int k = 0; k < kResourceCount; ++k) s.resources[k] = num(13 + size_t(k));
            s.rewardCount = uint8_t(num(20));
            if (s.rewardCount == 0) s.rewardType = -1;
            for (int k = 0; k < kBankArtifactSlots; ++k) s.artifacts[k] = uint8_t(num(22 + size_t(k)));
        }
    }
    ApplyNagaBankRules(t);
    out = std::move(t);
    return true;
}

void ApplyNagaBankRules(std::vector<CreatureBankSetup>& t) {
    // HD+ (HiHook 0x55c2b0 on GetSpreadsheet, handler 0x01096c10: in the text of CrBanks.txt, so before SoD_SP): the
    // Naga Bank's sulfur and gems change places on all levels when the first one's sulfur is 8, as in the game's file.
    constexpr int32_t kFileSulfur = 8;
    if (mod::HdMapRules() && t.size() > kNagaBank && t[kNagaBank].states[0].resources[kSulfur] == kFileSulfur) {
        for (CreatureBankState& s : t[kNagaBank].states) std::swap(s.resources[kSulfur], s.resources[kGems]);
        mod::NoteChange("HD+: the naga bank's gems");
    }
    // SoD_SP's NagaBank (HiHook 0x47a460, handler 0x10016f90 with 0x10016ea0, after the table is read): the Naga
    // Bank's (bank 5) gems of each level become sulfur (the game's crbanks.txt already gives sulfur: no change there).
    if (mod::SodSp(&mod::Options::SodSp::nagaBank) && t.size() > kNagaBank)
        for (CreatureBankState& s : t[kNagaBank].states)
            if (s.resources[kGems] != 0) {
                s.resources[kSulfur] = s.resources[kGems];
                s.resources[kGems] = 0;
                mod::NoteChange("NagaBank");
            }
}

bool LoadObjectTypeTable(const res::ExeImage& exe, const ObjectTypeExeData& data, const res::TextFile* objnames,
                         std::vector<ObjectTypeTraits>& out) {
    std::vector<ObjectTypeTraits> t(kObjectTypeCount);
    for (int i = 0; i < kObjectTypeCount; ++i) t[i].id = i;
    for (uint32_t va = data.idPairs; va < data.idPairsEnd; va += 8) {
        int32_t type, value;
        if (!ReadI32(exe, va, type) || !ReadI32(exe, va + 4, value) || type < 0 || type >= kObjectTypeCount) return false;
        t[type].id = value;
    }
    auto flags = [&](uint32_t begin, uint32_t end, uint8_t ObjectTypeTraits::*field) {
        for (uint32_t va = begin; va < end; va += 4) {
            int32_t type;
            if (!ReadI32(exe, va, type) || type < 0 || type >= kObjectTypeCount) return false;
            t[type].*field = 1;
        }
        return true;
    };
    if (!flags(data.decor, data.decorEnd, &ObjectTypeTraits::decor) ||
        !flags(data.canBeRemoved, data.canBeRemovedEnd, &ObjectTypeTraits::canBeRemoved) ||
        !flags(data.cannotEnter, data.cannotEnterEnd, &ObjectTypeTraits::cannotEnter) ||
        !flags(data.exitTop, data.exitTopEnd, &ObjectTypeTraits::exitTop))
        return false;
    out = t;  // names are empty before reading the TXT ("" from .rdata)
    if (!objnames || objnames->Count() < size_t(kObjectTypeCount)) return false;
    // Inlined here: philAI::philAI GOG 0x524360 (the folded empty constructor of the thrown allocation failure: no effect)
    // Inlined here: TRuntimeError::TRuntimeError GOG 0x49a0c0 (no objnames.txt: the throw; here false, the load fails)
    // Inlined here: ResourceManager::GetText GOG 0x55bdd0 (objnames.txt is loaded by the caller and passed in)
    for (int i = 0; i < kObjectTypeCount; ++i) out[i].name = objnames->Line(size_t(i));
    return true;
}

const int32_t kDwellingCreatures[kDwellingSubtypeCount] = {
    106, 96,  74,  66,  68,  10,  14,  112, 12,  94,  54,  104, 16,  113, 52,  18,  114, 30,  36,  86,
    98,  84,  44,  102, 26,  4,   72,  46,  110, 42,  100, 34,  80,  76,  78,  8,   38,  48,  90,  88,
    50,  82,  92,  28,  40,  22,  70,  115, 60,  108, 20,  24,  64,  62,  56,  58,  0,   2,   6,   118,
    120, 130, 132, 133, 134, 135, 136, 137, 24,  112, 113, 114, 115, 138, 139, 140, 141, 142, 143, 144};
const int32_t kDwelling4Creatures[kDwelling4SubtypeCount][4] = {{112, 114, 113, 115}, {32, 33, 116, 117}};

}  // namespace h3::game

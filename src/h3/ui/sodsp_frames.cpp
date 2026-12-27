#include "h3/ui/sodsp_frames.h"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <utility>
#include <vector>

#include "h3/res/def.h"
#include "h3/res/lod.h"

namespace h3::ui {

namespace {
struct AddedFrame {
    const char* def;   // the game's DEF, its first group
    const char* from;  // the archive's DEF, whose first frame is taken
    size_t frame;      // its number there: past the end the group grows to it
};
constexpr AddedFrame kAddedFrames[] = {
    {"cprsmall.def", "BQturret.def", 0x97},  // the arrow tower, creature 149 (+2)
    {"ScSelC.def", "SoDSP+.def", 3},         // after RoE, AB and SoD
};
}  // namespace

std::string FindSodSpArchive(const std::string& gameDir) {
    std::error_code ec;
    for (const auto& pack : std::filesystem::directory_iterator(gameDir + "\\_HD3_Data\\Packs", ec)) {
        const std::filesystem::path path = pack.path() / "SoD_SP.lod";
        if (std::filesystem::is_regular_file(path, ec)) return path.string();
    }
    return {};
}

bool AddSodSpFrames(res::ResourceContext& ctx, const std::string& archive) {
    res::LodArchive lod;
    if (archive.empty() || !lod.Open(archive)) return false;
    bool all = true;
    for (const AddedFrame& a : kAddedFrames) {
        const int index = lod.FindIndex(a.from);
        std::vector<uint8_t> data;
        std::unique_ptr<res::Def> from;
        if (index >= 0 && lod.Read(index, data)) from = res::ParseDef(data.data(), data.size(), a.from, ctx.format, nullptr);
        res::Def* to = res::LoadDef(ctx, a.def);
        if (!to || to->groups.empty() || !from || from->ownFrames.empty()) {
            all = false;
            continue;
        }
        std::vector<res::DefFrame*>& frames = to->groups[0].frames;
        frames.resize(std::max(frames.size(), a.frame + 1), nullptr);
        frames[a.frame] = from->ownFrames[0].get();
        to->groups[0].capacity = std::max(to->groups[0].capacity, uint32_t(frames.size()));
        to->ownFrames.push_back(std::move(from->ownFrames[0]));
    }
    return all;
}

}  // namespace h3::ui

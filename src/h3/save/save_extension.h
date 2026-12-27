#pragma once
// The mod version's chunk at the end of a saved game (docs/save-extension.md: the layout, why it starts with three zero
// bytes, what happens to a damaged or a newer one). No original function: the original and HD Mod never read it.
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace h3::save {

inline constexpr uint16_t kExtensionFormat = 1;  // the format this version writes and the newest it reads

// One entry: the generic place for a mod's data. Its reader is whoever knows the id.
struct ExtensionEntry {
    std::string id;  // 1..255 bytes
    uint16_t version = 1;
    std::vector<uint8_t> data;
    bool operator==(const ExtensionEntry& o) const { return id == o.id && version == o.version && data == o.data; }
};

enum class ExtensionState {
    kNone,     // no chunk
    kRead,     // entries holds it
    kDamaged,  // cut, a wrong size or checksum, a broken entry list: nothing taken, the bytes dropped
    kNewer,    // needs a newer reader: newerChunk holds it whole
};

// Everything of a save after the game's own data.
struct SaveTail {
    ExtensionState state = ExtensionState::kNone;
    std::vector<uint8_t> foreign;  // what is not our chunk: wzx_HW's chunk and HD+'s tail, byte for byte
    std::vector<ExtensionEntry> entries;
    std::vector<uint8_t> newerChunk;
};

// data[0..size): the save's bytes after the game's data.
SaveTail ReadSaveTail(const uint8_t* data, size_t size);
// The chunk alone; entries whose id or data the format cannot hold are left out.
std::vector<uint8_t> WriteExtension(const std::vector<ExtensionEntry>& entries);
// The foreign tail, then the newer chunk as it was read or else the chunk of `entries`.
std::vector<uint8_t> WriteSaveTail(const SaveTail& tail);

// The entry of that id; nullptr when there is none.
const ExtensionEntry* FindEntry(const std::vector<ExtensionEntry>& entries, const std::string& id);

// --- The entry "rules" ---
inline constexpr const char* kRulesEntry = "rules";
inline constexpr const char* kModVersionEntry = "mod.version";
inline constexpr uint16_t kRulesVersion = 1;

struct SavedRule {
    std::string id;  // "<group>.<key>"
    bool isText = false;
    int32_t number = 0;
    std::string text;
    uint32_t changedDay = 0;  // the day of the last change in this game; 0: as the game started
    bool operator==(const SavedRule& o) const {
        return id == o.id && isText == o.isText && number == o.number && text == o.text && changedDay == o.changedDay;
    }
};
ExtensionEntry WriteRules(const std::vector<SavedRule>& rules);
// false: another entry version or broken data (rules is then empty).
bool ReadRules(const ExtensionEntry& entry, std::vector<SavedRule>& rules);

}  // namespace h3::save

#pragma once
// Reading static data from the installed game exe (file reading only, no execution). Section bytes past a section's
// virtual size read as zero, as the loader leaves them. Tables that the game keeps in the
// exe's data sections (e.g. creature town/level/flags) are taken by the engine from here, not from its own sources:
// there is no game data in the repository. Reference: ENG SoD 3.2 HD (_HD3_Data\Heroes3.exe), ImageBase 0x400000.
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace h3::res {

class ExeImage {
public:
    // false - the file is missing or is not a PE x86.
    bool Open(const std::string& path);
    bool IsOpen() const { return !file_.empty(); }

    // Pointer to n bytes at a virtual address (in the file data) or nullptr if the range is not in a section with data.
    // The uninitialized tail of a section (.bss) is not read: nullptr.
    const uint8_t* At(uint32_t va, size_t n) const;
    // As At, only inside a section that is neither writable nor code (.rdata, .rsrc): data the running exe holds as the
    // file has it (the program's writes never reach it). The import address table is left out: the loader writes it.
    const uint8_t* AtConstant(uint32_t va, size_t n) const;
    // As At, only inside a section that is not writable (.text, .rdata, .rsrc): bytes the running exe never changes
    // (without the import address table, which the loader fills with the DLL functions' addresses).
    const uint8_t* AtReadOnly(uint32_t va, size_t n) const;
    // The null-terminated string at va read through AtReadOnly; false when a byte up to the terminator lies outside
    // the read-only sections.
    bool ReadOnlyString(uint32_t va, std::string& out) const;
    uint32_t U32(uint32_t va) const;  // 0 if the address is outside the data
    // The n bytes at va overlap the import address table (the loader's DLL function addresses: never below 0x10000).
    bool InImportTable(uint32_t va, size_t n) const;
    // Null-terminated string at the address; empty if the address is 0 or outside the data.
    std::string CString(uint32_t va) const;

private:
    struct Section {
        uint32_t va, rawSize, rawOffset, flags;
    };
    std::vector<uint8_t> file_;
    std::vector<Section> sections_;
    uint32_t iat_ = 0, iatSize_ = 0;  // the import address table (va, bytes)
};

}  // namespace h3::res

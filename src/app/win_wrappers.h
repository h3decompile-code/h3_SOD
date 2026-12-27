#pragma once
// Small Win32 wrappers of the original, ported 1:1 (homm3-decomp src/winfile.cpp, src/u2dvers.cpp, src/mousemgr.cpp).
// They are thin layers over the system calls; the diff tests (tests/difftest/diff_decomp_left.cpp) call the image's
// bodies on the same files and compare the results and the handles' positions.
//
//   File              winfile.obj GOG 0x5ffb20..0x5ffdc2: a CreateFileA handle with the game's open modes. The game
//                     reaches it through the network's save transfer (CNetMsgHandler's file send / receive: open,
//                     getLength, read, write, the destructor); seek*, getPosition and isOpen are only in its vtable.
//   FileVersionInfo   TFileVersionInfo (u2dvers.obj): getGameVersion's ProductVersion of the exe, read by
//                     TSingleSelectionWindow's constructor (the lobby's version string; claimed on LobbyWindow's
//                     constructor in h3/ui/menu/lobby.cpp, with the rest of that constructor).
//   CsLock            TCSLock (mousemgr.cpp): the mouse thread's critical-section guard.
//   GetAvailableDiskSpace  getAvailableDiskSpace GOG 0x50c7a0 (misc.cpp): the free bytes of the current drive, the
//                     main menu's and the lobby's low-disk-space checks.
#include <cstdint>
#include <string>

typedef struct _RTL_CRITICAL_SECTION RTL_CRITICAL_SECTION;

namespace app {

// File (winfile.h). The object of the original: vtable +0, m_file +4, m_lastError[256] +8 (never written in retail),
// m_open +0x108 (cleared by the constructor only).
class File {
public:
    enum Mode : uint32_t { kRead = 0x80000000u, kWrite = 0x40000000u, kReadWrite = 0xC0000000u };

    File();   // File::File GOG 0x5ffb20
    ~File();  // File::~File GOG 0x5ffb40
    File(const File&) = delete;
    File& operator=(const File&) = delete;

    static bool Exists(const char* filename);      // File::exists (inlined: _access(name, 0) == 0)
    static uint8_t Delete(const char* filename);  // File::deleteFile GOG 0x5ffb90
    uint8_t Close();                               // File::close GOG 0x5ffb70
    uint8_t Open(const char* filename, Mode mode);  // File::open GOG 0x5ffbc0
    uint8_t IsOpen() const;                        // File::isOpen GOG 0x5ffb60
    uint32_t Read(void* data, uint32_t bytes);     // File::read GOG 0x5ffc80
    uint32_t Write(const void* data, uint32_t bytes);  // File::write GOG 0x5ffc50
    uint32_t Seek(uint32_t bytesToSeek, uint32_t start);  // File::seek GOG 0x5ffd20
    uint32_t SeekBegin();                          // File::seekBegin GOG 0x5ffcd0
    uint32_t SeekEnd();                            // File::seekEnd GOG 0x5ffcb0
    uint32_t SeekCur(int32_t amount);              // File::seekCur GOG 0x5ffcf0
    uint32_t GetPosition();                        // File::getPosition GOG 0x5ffd70
    uint32_t GetLength();                          // File::getLength GOG 0x5ffd90

    void* Handle() const { return file_; }

private:
    void* file_ = nullptr;  // m_file: null when closed (INVALID_HANDLE_VALUE is never kept)
    uint8_t open_ = 0;      // m_open (written by the constructor only)
};

// TFileVersionInfo (u2dvers.h): the version resource of a file (GetFileVersionInfoA into a new[] block).
class FileVersionInfo {
public:
    explicit FileVersionInfo(const char* filename);  // TFileVersionInfo::TFileVersionInfo GOG 0x5eeda0
    ~FileVersionInfo();                              // TFileVersionInfo::~TFileVersionInfo GOG 0x5eedf0
    FileVersionInfo(const FileVersionInfo&) = delete;
    FileVersionInfo& operator=(const FileVersionInfo&) = delete;
    // TFileVersionInfo::getVersionInfo GOG 0x5eee00: "\StringFileInfo\040904B0\<name>", else the ANSI block
    // "\StringFileInfo\040904e4\<name>"; the value's bytes (its length as VerQueryValueA gives it, the terminating
    // zero included) into `buffer`, which is left alone when neither is found.
    bool GetVersionInfo(const char* name, std::string* buffer) const;
    bool HasData() const { return data_ != nullptr; }

private:
    char* data_ = nullptr;  // m_data
};

// TCSLock (mousemgr.cpp): EnterCriticalSection in the constructor, LeaveCriticalSection in the destructor.
class CsLock {
public:
    explicit CsLock(RTL_CRITICAL_SECTION* section);  // TCSLock::TCSLock GOG 0x50d890
    ~CsLock();                                       // TCSLock::~TCSLock GOG 0x50cd80
    CsLock(const CsLock&) = delete;
    CsLock& operator=(const CsLock&) = delete;

private:
    RTL_CRITICAL_SECTION* section_;  // m_section
};

// GetDiskFreeSpaceA's type: the seam a stand sets (a fixed drive) in place of the system's.
using GetDiskFreeSpaceFn = int(__stdcall*)(const char* root, unsigned long* sectorsPerCluster,
                                           unsigned long* bytesPerSector, unsigned long* freeClusters,
                                           unsigned long* totalClusters);
// getAvailableDiskSpace GOG 0x50c7a0: GetDiskFreeSpaceA(null) (the current directory's drive); 0 when it fails, else
// freeClusters * bytesPerSector * sectorsPerCluster in 32 bits (it wraps on a drive with 4 GB or more free, as in the
// image). `getDiskFreeSpace` null: the system's GetDiskFreeSpaceA.
uint32_t GetAvailableDiskSpace(GetDiskFreeSpaceFn getDiskFreeSpace = nullptr);

}  // namespace app

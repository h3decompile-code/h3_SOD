#include "app/win_wrappers.h"

#include <io.h>

#include "app/win.h"

namespace app {

// --- File (winfile.obj) ---

// File::File GOG 0x5ffb20: m_file and m_open cleared.
File::File() : file_(nullptr), open_(0) {}

// File::~File GOG 0x5ffb40: the handle closed when there is one.
File::~File() {
    if (file_) CloseHandle(file_);
}

// File::isOpen GOG 0x5ffb60.
uint8_t File::IsOpen() const { return file_ != nullptr; }

// File::close GOG 0x5ffb70.
uint8_t File::Close() {
    if (!file_) return 0;
    CloseHandle(file_);
    file_ = nullptr;
    return 1;
}

// File::exists (winfile.cpp:70, inlined into deleteFile and open).
bool File::Exists(const char* filename) { return _access(filename, 0) == 0; }

// File::deleteFile GOG 0x5ffb90.
uint8_t File::Delete(const char* filename) {
    if (!Exists(filename)) return 0;
    return DeleteFileA(filename) != 0;
}

// File::open GOG 0x5ffbc0: an existing file opened, a missing one created unless it is read; random access, others
// may read it.
uint8_t File::Open(const char* filename, Mode mode) {
    Close();
    constexpr DWORD kFlags = FILE_ATTRIBUTE_NORMAL | FILE_FLAG_RANDOM_ACCESS;
    if (Exists(filename)) {
        file_ = CreateFileA(filename, mode, FILE_SHARE_READ, nullptr, OPEN_EXISTING, kFlags, nullptr);
    } else {
        if (mode == kRead) return 0;
        file_ = CreateFileA(filename, mode, FILE_SHARE_READ, nullptr, CREATE_NEW, kFlags, nullptr);
    }
    if (file_ == INVALID_HANDLE_VALUE) {
        file_ = nullptr;
        return 0;
    }
    return 1;
}

// File::write GOG 0x5ffc50: the bytes written, 0 on a failure.
uint32_t File::Write(const void* data, uint32_t bytes) {
    if (!file_) return 0;
    DWORD written;
    return WriteFile(file_, data, bytes, &written, nullptr) ? written : 0;
}

// File::read GOG 0x5ffc80: the bytes read, 0 on a failure.
uint32_t File::Read(void* data, uint32_t bytes) {
    if (!file_) return 0;
    DWORD got;
    return ReadFile(file_, data, bytes, &got, nullptr) ? got : 0;
}

// File::seekEnd GOG 0x5ffcb0.
uint32_t File::SeekEnd() {
    if (!file_) return 0;
    return SetFilePointer(file_, 0, nullptr, FILE_END);
}

// File::seekBegin GOG 0x5ffcd0.
uint32_t File::SeekBegin() {
    if (!file_) return 0;
    return SetFilePointer(file_, 0, nullptr, FILE_BEGIN);
}

// File::seekCur GOG 0x5ffcf0.
uint32_t File::SeekCur(int32_t amount) {
    if (!file_) return 0;
    return SetFilePointer(file_, amount, nullptr, FILE_CURRENT);
}

// File::seek GOG 0x5ffd20: from the start, or from `start` (set first) onwards.
uint32_t File::Seek(uint32_t bytesToSeek, uint32_t start) {
    if (!file_) return 0;
    if (start == 0) return SetFilePointer(file_, LONG(bytesToSeek), nullptr, FILE_BEGIN);
    SetFilePointer(file_, LONG(start), nullptr, FILE_BEGIN);
    return SetFilePointer(file_, LONG(bytesToSeek), nullptr, FILE_CURRENT);
}

// File::getPosition GOG 0x5ffd70.
uint32_t File::GetPosition() {
    if (!file_) return 0;
    return SetFilePointer(file_, 0, nullptr, FILE_CURRENT);
}

// File::getLength GOG 0x5ffd90: the end's offset, the position restored (through the vtable's getPosition, seekEnd
// and seek).
uint32_t File::GetLength() {
    if (!file_) return 0;
    const uint32_t position = GetPosition();
    const uint32_t length = SeekEnd();
    Seek(position, 0);
    return length;
}

// --- TFileVersionInfo (u2dvers.obj) ---

// TFileVersionInfo::TFileVersionInfo GOG 0x5eeda0: GetFileVersionInfoSizeA (thunk GOG 0x6034f6), new[], then
// GetFileVersionInfoA (thunk GOG 0x6034f0) - the system calls themselves.
FileVersionInfo::FileVersionInfo(const char* filename) {
    DWORD ignoredHandle;
    const DWORD size = GetFileVersionInfoSizeA(filename, &ignoredHandle);
    if (size > 0) {
        data_ = new char[size];
        GetFileVersionInfoA(filename, 0, size, data_);
    } else {
        data_ = nullptr;
    }
}

// TFileVersionInfo::~TFileVersionInfo GOG 0x5eedf0.
FileVersionInfo::~FileVersionInfo() { delete[] data_; }

// TFileVersionInfo::getVersionInfo GOG 0x5eee00 (see the header): VerQueryValueA (thunk GOG 0x6034fc) itself.
bool FileVersionInfo::GetVersionInfo(const char* name, std::string* buffer) const {
    static const char kUnicodeBlock[] = "\\StringFileInfo\\040904B0\\";  // 0x643b24
    static const char kAnsiBlock[] = "\\StringFileInfo\\040904e4\\";     // 0x643b40
    if (!data_) return false;
    std::string subBlock = std::string(kUnicodeBlock) + name;
    void* value = nullptr;
    UINT length = 0;
    bool found = VerQueryValueA(data_, subBlock.c_str(), &value, &length) != 0;
    if (!found) {
        subBlock = std::string(kAnsiBlock) + name;
        found = VerQueryValueA(data_, subBlock.c_str(), &value, &length) != 0;
    }
    if (found) buffer->assign(static_cast<const char*>(value), length);
    return found;
}

// --- TCSLock (mousemgr.cpp) ---

// TCSLock::TCSLock GOG 0x50d890.
CsLock::CsLock(RTL_CRITICAL_SECTION* section) : section_(section) { EnterCriticalSection(section_); }

// TCSLock::~TCSLock GOG 0x50cd80.
CsLock::~CsLock() { LeaveCriticalSection(section_); }

// --- getAvailableDiskSpace (misc.cpp) ---

// getAvailableDiskSpace GOG 0x50c7a0: the four outputs start at 0; the product is unsigned 32-bit (imul, no check).
uint32_t GetAvailableDiskSpace(GetDiskFreeSpaceFn getDiskFreeSpace) {
    unsigned long sectorsPerCluster = 0;
    unsigned long bytesPerSector = 0;
    unsigned long numberOfFreeClusters = 0;
    unsigned long totalNumberOfClusters = 0;
    const GetDiskFreeSpaceFn fn = getDiskFreeSpace ? getDiskFreeSpace : &GetDiskFreeSpaceA;
    if (!fn(nullptr, &sectorsPerCluster, &bytesPerSector, &numberOfFreeClusters, &totalNumberOfClusters)) return 0;
    return uint32_t(numberOfFreeClusters) * uint32_t(bytesPerSector) * uint32_t(sectorsPerCluster);
}

}  // namespace app

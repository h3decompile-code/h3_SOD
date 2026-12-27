// See reserved_child.h.
#include "replay/reserved_child.h"

#include <windows.h>

#include <cstdio>
#include <cstdlib>

namespace replay {
namespace {
constexpr const char* kChildEnv = "H3_REPLAY_CHILD";
constexpr const char* kDesktop = "h3replay";
constexpr uintptr_t kBase = 0x400000;
constexpr size_t kReserve = 0x300000;
}  // namespace

bool RunInHiddenChild(int& exitCode) {
    if (GetEnvironmentVariableA(kChildEnv, nullptr, 0)) return false;
    exitCode = 2;
    char self[MAX_PATH];
    GetModuleFileNameA(nullptr, self, MAX_PATH);
    SetEnvironmentVariableA(kChildEnv, "1");
    const HDESK desktop = CreateDesktopA(kDesktop, nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    if (!desktop) {
        std::fprintf(stderr, "[replay] no desktop of its own: %lu\n", GetLastError());
        return true;
    }
    const HANDLE job = CreateJobObjectA(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limit{};
    limit.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limit, sizeof limit);
    std::string desktopName = kDesktop;
    STARTUPINFOA si{};
    si.cb = sizeof si;
    si.lpDesktop = &desktopName[0];
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    si.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
    si.hStdError = GetStdHandle(STD_ERROR_HANDLE);
    PROCESS_INFORMATION pi{};
    std::string cmd = GetCommandLineA();
    if (!CreateProcessA(self, &cmd[0], nullptr, nullptr, TRUE, CREATE_SUSPENDED | IDLE_PRIORITY_CLASS, nullptr, nullptr, &si, &pi)) {
        std::fprintf(stderr, "[replay] cannot restart itself: %lu\n", GetLastError());
        return true;
    }
    AssignProcessToJobObject(job, pi.hProcess);
    if (!VirtualAllocEx(pi.hProcess, reinterpret_cast<void*>(kBase), kReserve, MEM_RESERVE, PAGE_EXECUTE_READWRITE))
        std::fprintf(stderr, "[replay] 0x400000 not reserved: %lu\n", GetLastError());
    ResumeThread(pi.hThread);
    const char* minutes = std::getenv("H3_REPLAY_MINUTES");
    const DWORD limitMs = DWORD((minutes && *minutes ? std::atof(minutes) : 30.0) * 60000);
    if (WaitForSingleObject(pi.hProcess, limitMs) == WAIT_TIMEOUT) {
        std::fprintf(stderr, "[replay] time-out: ended\n");
        TerminateProcess(pi.hProcess, 3);
        WaitForSingleObject(pi.hProcess, 10000);
    }
    DWORD code = 2;
    GetExitCodeProcess(pi.hProcess, &code);
    exitCode = int(code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    CloseHandle(job);
    CloseDesktop(desktop);
    return true;
}

Message FromInput(const oracle::Input& i) {
    Message m;
    m.msg = i.msg;
    m.lParam = int32_t(i.lParam);
    m.x = i.x;
    m.y = i.y;
    m.qualifiers = i.qualifiers;
    m.character = i.character;
    if (i.msg == WM_KEYDOWN || i.msg == WM_KEYUP) m.wParam = MapVirtualKeyA(UINT(i.lParam >> 16) & 0xff, MAPVK_VSC_TO_VK);
    if (i.msg == WM_LBUTTONDOWN) m.wParam = MK_LBUTTON;
    if (i.msg == WM_RBUTTONDOWN) m.wParam = MK_RBUTTON;
    return m;
}

}  // namespace replay

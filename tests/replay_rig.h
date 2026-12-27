#pragma once
// A hidden game played through the control pipe by orders in words (replay_rows_smoke.cpp, replay_ways_smoke.cpp).
#include <windows.h>

#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include "app/control/json.h"
#include "app/control/pipe.h"

namespace test {

using app::control::Json;

// h3_game with its copies, ended together.
class Process {
public:
    bool Start(const std::string& commandLine) {
        std::vector<char> cl(commandLine.begin(), commandLine.end());
        cl.push_back(0);
        STARTUPINFOA si{};
        si.cb = sizeof si;
        PROCESS_INFORMATION p{};
        job_ = CreateJobObjectA(nullptr, nullptr);
        if (!CreateProcessA(nullptr, cl.data(), nullptr, nullptr, FALSE, IDLE_PRIORITY_CLASS | CREATE_NO_WINDOW | CREATE_SUSPENDED, nullptr, nullptr, &si, &p))
            return false;
        AssignProcessToJobObject(job_, p.hProcess);
        ResumeThread(p.hThread);
        CloseHandle(p.hThread);
        CloseHandle(p.hProcess);
        return true;
    }
    bool Ended(DWORD limitMs) const {
        const ULONGLONG until = GetTickCount64() + limitMs;
        JOBOBJECT_BASIC_ACCOUNTING_INFORMATION info{};
        do {
            Sleep(100);
            QueryInformationJobObject(job_, JobObjectBasicAccountingInformation, &info, sizeof info, nullptr);
        } while (info.ActiveProcesses && GetTickCount64() < until);
        return !info.ActiveProcesses;
    }
    ~Process() {
        if (!job_) return;
        TerminateJobObject(job_, 1);
        CloseHandle(job_);
    }

private:
    HANDLE job_ = nullptr;
};

class Pipe {
public:
    explicit Pipe(std::string name) : name_(std::move(name)) {}
    bool Connect() {
        std::string error;
        return client_.Connect(name_, 60000, &error);
    }
    Json Call(const std::string& method, const Json& params = Json::Object()) {
        Json request = Json::Object();
        request["jsonrpc"] = "2.0";
        request["id"] = ++id_;
        request["method"] = method;
        request["params"] = params;
        std::string line;
        said_.clear();
        if (!client_.Call(request.Dump(), line, 60000, &said_)) return Json();
        const std::optional<Json> r = Json::Parse(line, &said_);
        if (!r) return Json();
        if (const Json* e = r->Find("error")) said_ = e->Dump();
        return r->Find("result") ? *r->Find("result") : Json();
    }
    // The game waits for an input (on that screen).
    bool Waits(const char* screen, DWORD limitMs) {
        for (const ULONGLONG until = GetTickCount64() + limitMs; GetTickCount64() < until; Sleep(30)) {
            const Json s = Call("ui.screen");
            if (s.IsNull()) return false;
            if (s.Find("waitingForInput")->AsBool() && !s.Find("inputQueued")->AsInt() && !s.Find("inputQueued")->AsBool() &&
                (!screen || s.Find("screen")->AsString() == screen))
                return true;
        }
        return false;
    }
    bool Click(int x, int y, const char* screen) {
        Json p = Json::Object();
        p["x"] = x, p["y"] = y;
        // One menu leads to another of the same name: only another window tells that the click was taken, else it is given once more.
        constexpr int kTries = 3;
        constexpr DWORD kTaken = 3000;  // ms
        const bool stays = Call("ui.screen").Find("screen") && Call("ui.screen").Find("screen")->AsString() == screen;
        const std::string before = stays ? Window() : "";
        for (int i = 0; i < kTries; ++i) {
            Call("input.click", p);
            if (!Waits(screen, 60000)) return false;
            if (!stays) return true;
            for (const ULONGLONG until = GetTickCount64() + kTaken; GetTickCount64() < until; Sleep(30))
                if (Window() != before) return Waits(screen, 60000);
            std::printf("  the click at %d,%d changed nothing\n", x, y);
        }
        return true;  // a row that was chosen already
    }
    // One order, waited for; what went wrong, or nothing.
    std::string Order(const std::string& words) {
        std::istringstream in(words);
        std::string what, key;
        in >> what;
        Json p = Json::Object();
        std::string method;
        const auto number = [&](const char* name) {
            int n = 0;
            if (in >> n) p[name] = n;
        };
        if (what == "go") method = "play.go", number("x"), number("y"), p["z"] = 0, number("hero");
        if (what == "select") method = "play.select", number("hero");
        if (what == "w") method = "play.click", number("widget");
        if (what == "c" || what == "right") method = "play.click", number("x"), number("y"), p["right"] = what == "right";
        if (what == "yes" || what == "no") method = "play.answer", p["yes"] = what == "yes";
        if (what == "key") method = "play.key", in >> key, p["key"] = key;
        if (what == "end") method = "play.end_turn";
        if (what == "b") method = "play.battle", in >> key, p["order"] = key;
        Json begun;
        for (int tries = 0; begun.IsNull() && tries < 100; ++tries) {  // a busy game is asked again
            begun = Call(method, p);
            // So is one that has not got to its window yet: a walk is told as done between two of its steps now and then.
            if (begun.IsNull() && said_.find("busy") == std::string::npos && said_.find("not ready for this") == std::string::npos) return said_;
            if (begun.IsNull()) Sleep(100);
        }
        if (begun.IsNull()) return said_;
        Json which = Json::Object();
        which["action"] = begun.Find("action")->AsInt();
        for (;;) {
            const Json r = Call("play.result", which);
            if (r.IsNull()) return said_;
            const std::string status = r.Find("status")->AsString();
            if (status == "running") {
                Sleep(20);
                continue;
            }
            return status == "done" || status == "no_effect" ? "" : r.Dump();
        }
    }
    std::string Window() { return Call("look.window").Dump(); }

private:
    std::string name_, said_;
    app::control::PipeClient client_;
    int id_ = 0;
};

}  // namespace test

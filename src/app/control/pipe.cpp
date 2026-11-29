#include "app/control/pipe.h"

#include <windows.h>

#include <vector>

namespace app::control {

namespace {
constexpr DWORD kBufferSize = 64 * 1024;
constexpr size_t kMaxRequest = 4 * 1024 * 1024;  // a longer line without a newline closes the connection

std::string LastError(const char* what) {
    return std::string(what) + " failed (error " + std::to_string(GetLastError()) + ")";
}

// One overlapped operation finished: true with the byte count, false on an error or when `stop` was signalled first
// (the operation is then cancelled). timeoutMs INFINITE waits for ever.
bool Finish(HANDLE h, OVERLAPPED& ov, HANDLE stop, DWORD timeoutMs, DWORD& bytes, bool& stopped,
            bool* timedOut = nullptr) {
    stopped = false;
    if (timedOut) *timedOut = false;
    HANDLE events[2] = {ov.hEvent, stop};
    const DWORD n = stop ? 2 : 1;
    const DWORD w = WaitForMultipleObjects(n, events, FALSE, timeoutMs);
    if (w != WAIT_OBJECT_0) {
        CancelIo(h);
        GetOverlappedResult(h, &ov, &bytes, TRUE);  // the cancelled operation completes before ov goes away
        stopped = w == WAIT_OBJECT_0 + 1;
        if (timedOut) *timedOut = w == WAIT_TIMEOUT;
        return false;
    }
    return GetOverlappedResult(h, &ov, &bytes, FALSE) != FALSE;
}

bool WriteAll(HANDLE h, HANDLE ioEvent, HANDLE stop, const std::string& data, DWORD timeoutMs) {
    size_t at = 0;
    while (at < data.size()) {
        OVERLAPPED ov{};
        ov.hEvent = ioEvent;
        ResetEvent(ioEvent);
        const DWORD chunk = DWORD(data.size() - at < kBufferSize ? data.size() - at : kBufferSize);
        DWORD bytes = 0;
        bool stopped = false;
        if (!WriteFile(h, data.data() + at, chunk, nullptr, &ov) && GetLastError() != ERROR_IO_PENDING) return false;
        if (!Finish(h, ov, stop, timeoutMs, bytes, stopped)) return false;
        at += bytes;
    }
    return true;
}
}  // namespace

std::string PipePath(const std::string& name) {
    const std::string prefix = "\\\\.\\pipe\\";
    if (name.compare(0, prefix.size(), prefix) == 0) return name;
    return prefix + name;
}

// --- the server ---

PipeServer::~PipeServer() { Stop(); }

bool PipeServer::Start(const std::string& name, std::string* error) {
    path_ = PipePath(name);
    HANDLE pipe = CreateNamedPipeA(path_.c_str(), PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE,
                                   PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, 1,
                                   kBufferSize, kBufferSize, 0, nullptr);
    if (pipe == INVALID_HANDLE_VALUE) {
        if (error) *error = LastError(("CreateNamedPipe " + path_).c_str());
        return false;
    }
    pipe_ = pipe;
    stopEvent_ = CreateEventA(nullptr, TRUE, FALSE, nullptr);
    stopping_ = false;
    thread_ = std::thread([this] { Run(); });
    return true;
}

void PipeServer::Stop() {
    if (thread_.joinable()) {
        // Let the answers already made reach their clients.
        for (int i = 0; i < 100 && inFlight_ > 0; ++i) {
            bool waiting = false;
            {
                std::lock_guard<std::mutex> lock(mutex_);
                waiting = !queue_.empty();  // a request the game will not take any more
            }
            if (waiting) break;
            Sleep(10);
        }
        SetEvent(static_cast<HANDLE>(stopEvent_));
        {
            std::lock_guard<std::mutex> lock(mutex_);
            stopping_ = true;
        }
        cv_.notify_all();
        thread_.join();
    }
    if (pipe_) CloseHandle(static_cast<HANDLE>(pipe_)), pipe_ = nullptr;
    if (stopEvent_) CloseHandle(static_cast<HANDLE>(stopEvent_)), stopEvent_ = nullptr;
}

void PipeServer::Service(const std::function<std::string(const std::string&)>& handle) {
    std::deque<std::shared_ptr<Pending>> work;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        work.swap(queue_);
    }
    if (work.empty()) return;
    for (const auto& p : work) {
        std::string response = handle(p->request);
        std::lock_guard<std::mutex> lock(mutex_);
        p->response = std::move(response);
        p->done = true;
        ++answered_;
    }
    cv_.notify_all();
}

bool PipeServer::Exchange(void* pipe, void* ioEvent, const std::string& request, std::string& response) {
    auto p = std::make_shared<Pending>();
    p->request = request;
    struct InFlight {
        std::atomic<int>& n;
        explicit InFlight(std::atomic<int>& c) : n(c) { ++n; }
        ~InFlight() { --n; }
    } inFlight(inFlight_);
    {
        std::unique_lock<std::mutex> lock(mutex_);
        if (stopping_) return false;
        queue_.push_back(p);
        cv_.wait(lock, [&] { return p->done || stopping_; });
        if (!p->done) return false;
        response = p->response;
    }
    return WriteAll(static_cast<HANDLE>(pipe), static_cast<HANDLE>(ioEvent), static_cast<HANDLE>(stopEvent_),
                    response + "\n", INFINITE);
}

void PipeServer::Run() {
    HANDLE pipe = static_cast<HANDLE>(pipe_);
    HANDLE stop = static_cast<HANDLE>(stopEvent_);
    HANDLE ioEvent = CreateEventA(nullptr, TRUE, FALSE, nullptr);
    std::vector<char> chunk(kBufferSize);
    for (;;) {
        // Wait for a client.
        OVERLAPPED ov{};
        ov.hEvent = ioEvent;
        ResetEvent(ioEvent);
        bool connected = ConnectNamedPipe(pipe, &ov) != FALSE;
        if (!connected) {
            const DWORD e = GetLastError();
            if (e == ERROR_PIPE_CONNECTED) {
                connected = true;
            } else if (e == ERROR_IO_PENDING) {
                DWORD bytes = 0;
                bool stopped = false;
                connected = Finish(pipe, ov, stop, INFINITE, bytes, stopped);
                if (stopped) break;
            }
        }
        if (!connected) {
            DisconnectNamedPipe(pipe);
            if (WaitForSingleObject(stop, 100) == WAIT_OBJECT_0) break;
            continue;
        }
        // Serve its lines until it goes away.
        std::string buffer;
        bool stopped = false;
        for (;;) {
            OVERLAPPED rov{};
            rov.hEvent = ioEvent;
            ResetEvent(ioEvent);
            DWORD bytes = 0;
            if (!ReadFile(pipe, chunk.data(), kBufferSize, nullptr, &rov) && GetLastError() != ERROR_IO_PENDING) break;
            if (!Finish(pipe, rov, stop, INFINITE, bytes, stopped)) break;
            buffer.append(chunk.data(), bytes);
            bool ok = true;
            size_t nl;
            while (ok && (nl = buffer.find('\n')) != std::string::npos) {
                std::string line = buffer.substr(0, nl);
                buffer.erase(0, nl + 1);
                if (!line.empty() && line.back() == '\r') line.pop_back();
                if (line.find_first_not_of(" \t") == std::string::npos) continue;
                std::string response;
                ok = Exchange(pipe, ioEvent, line, response);
            }
            if (!ok || buffer.size() > kMaxRequest) break;
        }
        DisconnectNamedPipe(pipe);
        if (stopped || WaitForSingleObject(stop, 0) == WAIT_OBJECT_0) break;
    }
    CloseHandle(ioEvent);
}

// --- the client ---

bool PipeClient::Connect(const std::string& name, int timeoutMs, std::string* error) {
    Close();
    const std::string path = PipePath(name);
    const DWORD start = GetTickCount();
    for (;;) {
        HANDLE h = CreateFileA(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                               FILE_FLAG_OVERLAPPED, nullptr);
        if (h != INVALID_HANDLE_VALUE) {
            pipe_ = h;
            ioEvent_ = CreateEventA(nullptr, TRUE, FALSE, nullptr);
            buffer_.clear();
            return true;
        }
        const DWORD e = GetLastError();
        const DWORD elapsed = GetTickCount() - start;
        if (int(elapsed) >= timeoutMs) {
            if (error)
                *error = "cannot connect to " + path + " (error " + std::to_string(e) +
                         (e == ERROR_FILE_NOT_FOUND ? ": no h3_game serves it - start it with --control" : "") +
                         (e == ERROR_PIPE_BUSY ? ": another client is connected" : "") + ")";
            return false;
        }
        if (e == ERROR_PIPE_BUSY) WaitNamedPipeA(path.c_str(), 200);
        else Sleep(100);
    }
}

bool PipeClient::Call(const std::string& requestLine, std::string& responseLine, int timeoutMs, std::string* error) {
    if (!pipe_) {
        if (error) *error = "not connected";
        return false;
    }
    HANDLE h = static_cast<HANDLE>(pipe_);
    HANDLE ev = static_cast<HANDLE>(ioEvent_);
    const DWORD start = GetTickCount();
    auto left = [&]() -> DWORD {
        const DWORD used = GetTickCount() - start;
        return used >= DWORD(timeoutMs) ? 0 : DWORD(timeoutMs) - used;
    };
    if (!WriteAll(h, ev, nullptr, requestLine + "\n", left())) {
        if (error) *error = LastError("writing to the pipe");
        Close();
        return false;
    }
    std::vector<char> chunk(kBufferSize);
    for (;;) {
        const size_t nl = buffer_.find('\n');
        if (nl != std::string::npos) {
            responseLine = buffer_.substr(0, nl);
            buffer_.erase(0, nl + 1);
            if (!responseLine.empty() && responseLine.back() == '\r') responseLine.pop_back();
            return true;
        }
        OVERLAPPED ov{};
        ov.hEvent = ev;
        ResetEvent(ev);
        DWORD bytes = 0;
        bool stopped = false, timedOut = false;
        if ((!ReadFile(h, chunk.data(), kBufferSize, nullptr, &ov) && GetLastError() != ERROR_IO_PENDING) ||
            !Finish(h, ov, nullptr, left(), bytes, stopped, &timedOut)) {
            if (error)
                *error = timedOut ? "the game did not answer in time (busy, or not at a safe point)"
                                  : LastError("reading from the pipe");
            Close();
            return false;
        }
        buffer_.append(chunk.data(), bytes);
    }
}

void PipeClient::Close() {
    if (pipe_) CloseHandle(static_cast<HANDLE>(pipe_)), pipe_ = nullptr;
    if (ioEvent_) CloseHandle(static_cast<HANDLE>(ioEvent_)), ioEvent_ = nullptr;
    buffer_.clear();
}

}  // namespace app::control

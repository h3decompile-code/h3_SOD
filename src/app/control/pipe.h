#pragma once
// The control API's transport (Windows): a local named pipe carrying one JSON request per line and one response per
// line (api.h). h3_game serves it only with --control NAME (off by default); h3_mcp and the tests are its clients.
//
// The server's pipe thread does the I/O only: it hands each request line to the game thread and waits for the answer.
// The game thread answers in PipeServer::Service, called at its safe point (Platform::Pump, between messages), so every
// query and command runs on the game thread and sees a consistent state. One client at a time; the pipe rejects remote
// clients and keeps the default security (the creating user and administrators may write).
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

namespace app::control {

// "\\.\pipe\" + name, unless the name is a full pipe path already.
std::string PipePath(const std::string& name);

class PipeServer {
public:
    PipeServer() = default;
    ~PipeServer();
    PipeServer(const PipeServer&) = delete;
    PipeServer& operator=(const PipeServer&) = delete;

    // The pipe created and its thread started. false with *error set when the pipe cannot be made (name in use).
    bool Start(const std::string& name, std::string* error);
    // The thread stopped and the pipe closed. Answers already made are written first (an app.quit's answer reaches
    // its client); a request the game never took is dropped (the client sees the pipe close).
    void Stop();
    bool Running() const { return thread_.joinable(); }

    // Game thread: every request waiting is answered by `handle` (request line -> response line).
    void Service(const std::function<std::string(const std::string&)>& handle);
    // Requests answered so far (diagnostics).
    uint64_t Answered() const { return answered_; }

private:
    struct Pending {
        std::string request, response;
        bool done = false;
    };
    void Run();
    bool Exchange(void* pipe, void* ioEvent, const std::string& request, std::string& response);

    std::string path_;
    std::thread thread_;
    void* stopEvent_ = nullptr;
    void* pipe_ = nullptr;
    std::mutex mutex_;
    std::condition_variable cv_;
    std::deque<std::shared_ptr<Pending>> queue_;
    bool stopping_ = false;
    std::atomic<uint64_t> answered_{0};
    std::atomic<int> inFlight_{0};  // requests taken and not yet written back (Stop lets them finish, 1 s at most)
};

// A client of the pipe (h3_mcp, the smoke test).
class PipeClient {
public:
    PipeClient() = default;
    ~PipeClient() { Close(); }
    PipeClient(const PipeClient&) = delete;
    PipeClient& operator=(const PipeClient&) = delete;

    // Connects, retrying until timeoutMs (the game may still be starting). false with *error set.
    bool Connect(const std::string& name, int timeoutMs, std::string* error);
    bool Connected() const { return pipe_ != nullptr; }
    // One request line out, one response line back within timeoutMs. false (and the connection closed) on a broken
    // pipe or a timeout, *error set.
    bool Call(const std::string& requestLine, std::string& responseLine, int timeoutMs, std::string* error);
    void Close();

private:
    void* pipe_ = nullptr;
    void* ioEvent_ = nullptr;
    std::string buffer_;  // bytes read past the last line
};

}  // namespace app::control

#pragma once
// h3_mcp's protocol core: the Model Context Protocol (MCP) over stdio, newline-delimited JSON-RPC 2.0, exposing every
// method of the control API (api.h) as a tool named ToolName(method) ("game.hero" -> "h3_game_hero"). Portable and
// transport-free: h3_mcp (mcp_main.cpp) gives it the pipe to h3_game as its backend, h3_unit a fake one.
//
// Handled: initialize, notifications/* (ignored), ping, tools/list, tools/call. A tool call's answer carries the
// game's result as JSON text (content[0]) and as structuredContent when it is an object; a refused call
// (the game's error, no game to connect to, a timeout) is a tool result with isError true, as MCP asks.
#include <functional>
#include <optional>
#include <string>

#include "app/control/json.h"

namespace app::control {

class McpServer {
public:
    // The backend: one API call (method, params) -> true with the result, or false with the error text.
    using Backend = std::function<bool(const std::string& method, const Json& params, Json& result, std::string& error)>;
    explicit McpServer(Backend backend) : backend_(std::move(backend)) {}

    // One incoming line -> the response line, or nullopt when the message needs no answer (a notification).
    std::optional<std::string> HandleLine(const std::string& line);
    Json HandleMessage(const Json& message, bool& answer);

    // The tool list as tools/list returns it.
    static Json ToolList();

private:
    Backend backend_;
};

// The default protocol version (the client's is echoed when it sends one).
constexpr const char* kMcpProtocolVersion = "2025-06-18";

}  // namespace app::control

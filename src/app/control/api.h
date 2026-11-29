#pragma once
// The control API's schema and dispatcher (docs/architecture-plan.md 3.7; re/notes/mcp-control.md is the reference).
// Portable: h3_game serves the methods, h3_mcp publishes the same table as MCP tools, h3_unit tests both.
//
// Wire format (one JSON value per line, UTF-8; JSON-RPC 2.0 shaped):
//   request   {"jsonrpc":"2.0","id":7,"method":"game.hero","params":{"id":3}}
//   result    {"jsonrpc":"2.0","id":7,"result":{...}}
//   error     {"jsonrpc":"2.0","id":7,"error":{"code":-32602,"message":"..."}}
// A request without "id" is still answered (id null). Every method takes an object of named parameters (or none).
//
// The schema is versioned: kApiVersion grows when a method changes incompatibly; adding methods or result fields
// keeps the version (clients ignore what they do not know). api.version and api.describe give the version and the
// whole method table at run time.
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "app/control/json.h"

namespace app::control {

constexpr int kApiVersion = 1;

// JSON-RPC error codes, plus our own (-32000..-32099 are the server's range).
enum ErrorCode {
    kParseError = -32700,
    kInvalidRequest = -32600,
    kMethodNotFound = -32601,
    kInvalidParams = -32602,
    kInternalError = -32603,
    kNotAvailable = -32001,  // the method cannot run in the game's current state (no game, wrong screen, ...)
    kGameBusy = -32002,      // the game did not reach a safe point in time (the transport's timeout)
};

// Thrown by a handler; becomes the error response.
struct ApiError {
    int code;
    std::string message;
};

enum class MethodKind { kQuery, kCommand };

struct MethodInfo {
    const char* name;         // "game.hero"
    MethodKind kind;
    const char* description;  // one paragraph, for api.describe and the MCP tool list
    const char* params;       // the parameters' JSON Schema (an object schema), as text
};

// Every method of this API version, in the order of re/notes/mcp-control.md.
const std::vector<MethodInfo>& Methods();
const MethodInfo* FindMethod(const std::string& name);
// The MCP tool name of a method: "h3_" + the name with '.' -> '_' ("game.hero" -> "h3_game_hero").
std::string ToolName(const std::string& method);
// The method of an MCP tool name, or "" when there is none.
std::string MethodOfTool(const std::string& tool);

// The check of params against a method's schema: the subset of JSON Schema the table uses (type object with
// properties of type integer / number / string / boolean / array / object, "enum" of strings, "minimum" / "maximum",
// "required", additionalProperties false). "" when valid, else the reason.
std::string ValidateParams(const Json& schema, const Json& params);

class Dispatcher {
public:
    using Handler = std::function<Json(const Json& params)>;
    Dispatcher();
    // A handler of a method of the table (a name not in the table is a programming error: refused, false).
    bool Register(const std::string& method, Handler h);
    bool Registered(const std::string& method) const { return handlers_.count(method) != 0; }
    // One call: the params checked against the schema, the handler run. The result, or throws ApiError.
    Json Call(const std::string& method, const Json& params);
    // One request object -> the response object (never throws).
    Json HandleRequest(const Json& request);
    // One request line -> the response line (never throws).
    std::string HandleLine(const std::string& line);

private:
    std::map<std::string, Handler> handlers_;
    std::map<std::string, Json> schemas_;  // parsed once
};

// The game's events (events.poll): numbered from 1, the last `capacity` kept.
class EventLog {
public:
    explicit EventLog(size_t capacity = 1000) : capacity_(capacity) {}
    // {"seq":n,"type":type,"data":data} appended; returns n.
    uint64_t Add(const std::string& type, Json data);
    // The events with seq > since, at most max: {"events":[...],"next":<the last seq returned, or since>,
    // "dropped":<events past `since` no longer kept>}.
    Json Poll(uint64_t since, size_t max) const;
    uint64_t LastSeq() const { return next_ - 1; }

private:
    size_t capacity_;
    uint64_t next_ = 1;
    std::deque<Json> events_;
};

// The response objects.
Json MakeResult(const Json& id, Json result);
Json MakeError(const Json& id, int code, const std::string& message);

}  // namespace app::control

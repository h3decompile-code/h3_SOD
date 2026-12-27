#include "app/control/mcp.h"

#include "app/control/api.h"

namespace app::control {

namespace {
constexpr const char* kInstructions =
    "Tools to inspect and drive a running h3_game (a Heroes of Might and Magic III reimplementation) started with "
    "--control. Queries (h3_game_*, h3_map_*, h3_ui_*, h3_events_poll) only read the game; h3_input_* give input as a "
    "user would (coordinates of the presented frame, keys), h3_game_end_turn presses End Turn. Start with h3_ui_screen to see "
    "where the game is; poll h3_events_poll for turns, battles and dialogs.";

Json ToolText(const std::string& text, bool isError) {
    Json r = Json::Object();
    Json& content = r["content"] = Json::Array();
    Json t = Json::Object();
    t["type"] = "text";
    t["text"] = text;
    content.Push(std::move(t));
    r["isError"] = isError;
    return r;
}
}  // namespace

Json McpServer::ToolList() {
    Json r = Json::Object();
    Json& tools = r["tools"] = Json::Array();
    for (const MethodInfo& m : Methods()) {
        Json t = Json::Object();
        t["name"] = ToolName(m.name);
        t["title"] = m.name;
        t["description"] = std::string(m.kind == MethodKind::kQuery ? "[query] " : "[command] ") + m.description;
        std::optional<Json> schema = Json::Parse(m.params);
        t["inputSchema"] = schema ? *schema : Json::Object();
        Json& annotations = t["annotations"] = Json::Object();
        annotations["readOnlyHint"] = m.kind == MethodKind::kQuery;
        tools.Push(std::move(t));
    }
    return r;
}

Json McpServer::HandleMessage(const Json& message, bool& answer) {
    answer = false;
    if (!message.IsObject()) {
        answer = true;
        return MakeError(Json(), kInvalidRequest, "a message is an object");
    }
    const Json* idp = message.Find("id");
    const Json* methodp = message.Find("method");
    if (!methodp) return Json();  // a response to us (we send no requests): ignored
    answer = idp != nullptr;      // notifications get no answer
    const Json id = idp ? *idp : Json();
    const std::string method = methodp->AsString();
    const Json* paramsp = message.Find("params");
    const Json params = paramsp ? *paramsp : Json::Object();

    if (method == "initialize") {
        Json r = Json::Object();
        const Json* v = params.Find("protocolVersion");
        r["protocolVersion"] = v && v->IsString() ? v->AsString() : std::string(kMcpProtocolVersion);
        Json& caps = r["capabilities"] = Json::Object();
        caps["tools"]["listChanged"] = false;
        Json& info = r["serverInfo"] = Json::Object();
        info["name"] = "h3_mcp";
        info["version"] = "1." + std::to_string(kApiVersion);
        r["instructions"] = kInstructions;
        return MakeResult(id, std::move(r));
    }
    if (method == "ping") return MakeResult(id, Json::Object());
    if (method == "tools/list") return MakeResult(id, ToolList());
    if (method == "tools/call") {
        const std::string tool = params.Find("name") ? params.Find("name")->AsString() : "";
        const std::string apiMethod = MethodOfTool(tool);
        if (apiMethod.empty()) return MakeError(id, kInvalidParams, "unknown tool '" + tool + "'");
        const Json* args = params.Find("arguments");
        Json result;
        std::string error;
        if (!backend_(apiMethod, args && !args->IsNull() ? *args : Json::Object(), result, error))
            return MakeResult(id, ToolText(error, true));
        Json r = ToolText(result.Dump(), false);
        if (result.IsObject()) r["structuredContent"] = result;
        return MakeResult(id, std::move(r));
    }
    if (method.compare(0, 14, "notifications/") == 0) {
        answer = false;
        return Json();
    }
    return MakeError(id, kMethodNotFound, "method '" + method + "' is not supported");
}

std::optional<std::string> McpServer::HandleLine(const std::string& line) {
    std::string error;
    const std::optional<Json> message = Json::Parse(line, &error);
    if (!message) return MakeError(Json(), kParseError, error).Dump();
    bool answer = false;
    Json r = HandleMessage(*message, answer);
    if (!answer) return std::nullopt;
    return r.Dump();
}

}  // namespace app::control

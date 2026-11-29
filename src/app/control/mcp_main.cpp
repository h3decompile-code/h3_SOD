// h3_mcp: the control API of a running h3_game as an MCP server over stdio (re/notes/mcp-control.md).
//
//   h3_mcp [--pipe NAME] [--timeout MS]
//
// NAME is the pipe h3_game serves (h3_game --control NAME); default H3_CONTROL_PIPE or "h3_control". The game is
// connected on the first tool call and again after it went away, so h3_mcp may start before the game. MS bounds one
// call (default 30000): the game answers at its next pump, which a long computer turn can delay. stdout carries only
// the protocol; diagnostics go to stderr.
#include <fcntl.h>
#include <io.h>

#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <string>

#include "app/control/api.h"
#include "app/control/mcp.h"
#include "app/control/pipe.h"

using app::control::Json;

int main(int argc, char** argv) {
    std::string pipe;
    if (const char* e = std::getenv("H3_CONTROL_PIPE")) pipe = e;
    if (pipe.empty()) pipe = "h3_control";
    int timeoutMs = 30000;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--pipe" && i + 1 < argc) pipe = argv[++i];
        else if (a == "--timeout" && i + 1 < argc) timeoutMs = std::atoi(argv[++i]);
        else {
            std::fprintf(stderr, "usage: h3_mcp [--pipe NAME] [--timeout MS]\n");
            return 2;
        }
    }
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);

    app::control::PipeClient client;
    long long nextId = 1;
    app::control::McpServer server([&](const std::string& method, const Json& params, Json& result,
                                       std::string& error) {
        for (int attempt = 0; attempt < 2; ++attempt) {  // a stale connection (the game restarted) is retried once
            if (!client.Connected() && !client.Connect(pipe, attempt ? 3000 : 1000, &error)) return false;
            Json request = Json::Object();
            request["jsonrpc"] = "2.0";
            request["id"] = nextId++;
            request["method"] = method;
            request["params"] = params;
            std::string line;
            if (!client.Call(request.Dump(), line, timeoutMs, &error)) {
                // Resent only when it never reached the game (a command must not run twice).
                if (error.find("writing") == std::string::npos) return false;
                continue;
            }
            const std::optional<Json> response = Json::Parse(line, &error);
            if (!response) return false;
            if (const Json* e = response->Find("error")) {
                error = "h3_game error " + std::to_string(e->Find("code") ? e->Find("code")->AsInt() : 0) + ": " +
                        (e->Find("message") ? e->Find("message")->AsString() : std::string());
                return false;
            }
            const Json* r = response->Find("result");
            result = r ? *r : Json();
            return true;
        }
        return false;
    });

    std::fprintf(stderr, "h3_mcp: control API v%d over pipe %s\n", app::control::kApiVersion,
                 app::control::PipePath(pipe).c_str());
    std::string line;
    while (std::getline(std::cin, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.find_first_not_of(" \t") == std::string::npos) continue;
        if (const std::optional<std::string> out = server.HandleLine(line)) {
            std::fwrite(out->data(), 1, out->size(), stdout);
            std::fputc('\n', stdout);
            std::fflush(stdout);
        }
    }
    return 0;
}

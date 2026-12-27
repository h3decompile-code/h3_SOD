// The control API's portable parts (src/app/control): JSON, the method table and its schemas, the dispatcher, the
// event log, the screenshot files, the MCP protocol core and the named pipe (a loopback server and client).
#include <windows.h>

#include <atomic>
#include <set>
#include <string>
#include <thread>

#include "app/control/api.h"
#include "app/control/image_file.h"
#include "app/control/json.h"
#include "app/control/mcp.h"
#include "app/control/pipe.h"
#include "test.h"

using namespace app::control;

namespace {
Json P(const char* text) {
    std::optional<Json> j = Json::Parse(text);
    CHECK(j.has_value());
    return j ? *j : Json();
}
}  // namespace

TEST(Control_JsonRoundTrip) {
    const char* text =
        R"({"a":1,"b":-2.5,"c":"x\"y\\z\n","d":[true,false,null],"e":{"f":[]},"g":12345678901234,"h":"\u00e9\ud83d\ude00"})";
    const std::optional<Json> j = Json::Parse(text);
    CHECK(j.has_value());
    CHECK_EQ(j->Find("a")->AsInt(), 1);
    CHECK(j->Find("a")->IsInteger());
    CHECK_EQ(j->Find("b")->AsDouble(), -2.5);
    CHECK(!j->Find("b")->IsInteger());
    CHECK((j->Find("c")->AsString()) == (std::string("x\"y\\z\n")));
    CHECK_EQ(j->Find("d")->Size(), size_t(3));
    CHECK(j->Find("d")->At(2).IsNull());
    CHECK(j->Find("e")->Find("f")->IsArray());
    CHECK_EQ(j->Find("g")->AsInt(), 12345678901234LL);
    CHECK((j->Find("h")->AsString()) == (std::string("\xc3\xa9\xf0\x9f\x98\x80")));  // UTF-8 of U+00E9 and U+1F600
    // Dump and parse again: equal; the dump keeps the key order and has no newline.
    const std::string d = j->Dump();
    CHECK(d.find('\n') == std::string::npos);
    CHECK(d.compare(0, 6, "{\"a\":1") == 0);
    const std::optional<Json> again = Json::Parse(d);
    CHECK(again.has_value() && *again == *j);
    // Building.
    Json o = Json::Object();
    o["x"] = 3;
    o["list"].Push("a");
    o["list"].Push(Json());
    CHECK((o.Dump()) == (std::string(R"({"x":3,"list":["a",null]})")));
    CHECK((Json(0.5).Dump()) == (std::string("0.5")));
    CHECK((JsonQuote(std::string("\x01"))) == (std::string("\"\\u0001\"")));
}

TEST(Control_JsonErrors) {
    for (const char* bad : {"", "{", "[1,]", "{\"a\" 1}", "tru", "\"abc", "01", "1.", "{\"a\":1}x", "\"\\ud800\"",
                            "\"a\nb\"", "[1 2]", "{1:2}"}) {
        std::string error;
        CHECK(!Json::Parse(bad, &error).has_value());
        CHECK(!error.empty());
    }
    std::string deep(200, '[');
    deep += std::string(200, ']');
    CHECK(!Json::Parse(deep).has_value());  // nesting limit
    CHECK(Json::Parse("  [ 1 , {\"a\" : [ ] } ]  ").has_value());
}

TEST(Control_MethodTable) {
    std::set<std::string> names, tools;
    for (const MethodInfo& m : Methods()) {
        CHECK(names.insert(m.name).second);
        const std::string tool = ToolName(m.name);
        CHECK(tools.insert(tool).second);
        CHECK((MethodOfTool(tool)) == (std::string(m.name)));
        for (const char c : tool) CHECK((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_');
        // Every schema parses and is an object schema.
        std::string error;
        const std::optional<Json> s = Json::Parse(m.params, &error);
        CHECK(s.has_value());
        if (s) {
            CHECK((s->Find("type")->AsString()) == (std::string("object")));
            CHECK(s->Find("properties") && s->Find("properties")->IsObject());
            if (const Json* req = s->Find("required"))
                for (const Json& r : req->Elements()) CHECK(s->Find("properties")->Has(r.AsString()));
        }
        CHECK(std::string(m.description).size() > 20);
    }
    CHECK((ToolName("game.hero")) == (std::string("h3_game_hero")));
    CHECK(MethodOfTool("h3_nothing").empty());
    for (const char* required : {"game.date", "game.players", "game.heroes", "game.hero", "game.towns", "game.town",
                                 "map.cells", "map.objects", "ui.screen", "ui.screenshot", "ui.record", "events.poll"})
        CHECK(FindMethod(required) != nullptr);
}

TEST(Control_ValidateParams) {
    const Json schema = P(FindMethod("map.cells")->params);
    CHECK((ValidateParams(schema, P(R"({"x":1,"y":2})"))) == (std::string()));
    CHECK((ValidateParams(schema, P(R"({"x":1,"y":2,"z":1,"w":3,"h":4})"))) == (std::string()));
    CHECK(ValidateParams(schema, P(R"({"x":1})")).find("missing parameter 'y'") != std::string::npos);
    CHECK(ValidateParams(schema, P(R"({"x":1,"y":"2"})")).find("must be an integer") != std::string::npos);
    CHECK(ValidateParams(schema, P(R"({"x":1.5,"y":2})")).find("must be an integer") != std::string::npos);
    CHECK(ValidateParams(schema, P(R"({"x":1,"y":2,"q":0})")).find("unknown parameter 'q'") != std::string::npos);
    CHECK(ValidateParams(schema, P(R"({"x":-1,"y":2})")).find("below") != std::string::npos);
    CHECK(ValidateParams(schema, P(R"({"x":1,"y":2,"z":2})")).find("above") != std::string::npos);
    CHECK(ValidateParams(schema, P("[]")).find("must be an object") != std::string::npos);
    const Json shot = P(FindMethod("ui.screenshot")->params);
    CHECK((ValidateParams(shot, P(R"({"path":"a.png","format":"bmp"})"))) == (std::string()));
    CHECK(ValidateParams(shot, P(R"({"path":"a.png","format":"gif"})")).find("outside its list") != std::string::npos);
    // A parameter without a type (input.key's scan code or name) takes either.
    const Json key = P(FindMethod("input.key")->params);
    CHECK((ValidateParams(key, P(R"({"key":28})"))) == (std::string()));
    CHECK((ValidateParams(key, P(R"({"key":"enter"})"))) == (std::string()));
}

TEST(Control_Dispatcher) {
    Dispatcher d;
    CHECK(!d.Register("no.such.method", [](const Json&) { return Json(); }));
    CHECK(d.Register("game.hero", [](const Json& p) {
        if (p.Find("id")->AsInt() == 99) throw ApiError{kNotAvailable, "no game"};
        Json r = Json::Object();
        r["id"] = p.Find("id")->AsInt();
        return r;
    }));
    auto call = [&](const char* line) { return P(d.HandleLine(line).c_str()); };
    Json r = call(R"({"jsonrpc":"2.0","id":5,"method":"game.hero","params":{"id":3}})");
    CHECK_EQ(r.Find("id")->AsInt(), 5);
    CHECK_EQ(r.Find("result")->Find("id")->AsInt(), 3);
    CHECK(!r.Has("error"));
    r = call(R"({"id":"s","method":"game.hero","params":{"id":99}})");
    CHECK((r.Find("id")->AsString()) == (std::string("s")));
    CHECK_EQ(r.Find("error")->Find("code")->AsInt(), kNotAvailable);
    r = call(R"({"id":1,"method":"game.hero","params":{}})");
    CHECK_EQ(r.Find("error")->Find("code")->AsInt(), kInvalidParams);
    r = call(R"({"id":1,"method":"game.town","params":{"id":0}})");  // in the table, not registered here
    CHECK_EQ(r.Find("error")->Find("code")->AsInt(), kNotAvailable);
    r = call(R"({"id":1,"method":"nothing"})");
    CHECK_EQ(r.Find("error")->Find("code")->AsInt(), kMethodNotFound);
    r = call(R"({"id":1})");
    CHECK_EQ(r.Find("error")->Find("code")->AsInt(), kInvalidRequest);
    r = call("not json");
    CHECK_EQ(r.Find("error")->Find("code")->AsInt(), kParseError);
    CHECK(r.Find("id")->IsNull());
    // The built-in methods.
    r = call(R"({"id":2,"method":"api.version"})");
    CHECK_EQ(r.Find("result")->Find("version")->AsInt(), kApiVersion);
    CHECK_EQ(r.Find("result")->Find("methods")->Size(), Methods().size());
    r = call(R"({"id":3,"method":"api.describe","params":{}})");
    const Json& list = *r.Find("result")->Find("methods");
    CHECK_EQ(list.Size(), Methods().size());
    bool sawHero = false;
    for (const Json& m : list.Elements()) {
        CHECK(m.Find("params")->IsObject());
        if (m.Find("name")->AsString() == "game.hero") sawHero = m.Find("available")->AsBool();
        if (m.Find("name")->AsString() == "game.town") CHECK(!m.Find("available")->AsBool());
    }
    CHECK(sawHero);
}

TEST(Control_EventLog) {
    EventLog log(3);
    CHECK_EQ(log.Poll(0, 10).Find("events")->Size(), size_t(0));
    for (int i = 0; i < 5; ++i) {
        Json d = Json::Object();
        d["i"] = i;
        CHECK_EQ(log.Add("tick", d), uint64_t(i + 1));
    }
    Json r = log.Poll(0, 10);  // only the last three are kept
    CHECK_EQ(r.Find("events")->Size(), size_t(3));
    CHECK_EQ(r.Find("events")->At(0).Find("seq")->AsInt(), 3);
    CHECK_EQ(r.Find("dropped")->AsInt(), 2);
    CHECK_EQ(r.Find("next")->AsInt(), 5);
    r = log.Poll(3, 1);
    CHECK_EQ(r.Find("events")->Size(), size_t(1));
    CHECK_EQ(r.Find("events")->At(0).Find("data")->Find("i")->AsInt(), 3);
    CHECK_EQ(r.Find("next")->AsInt(), 4);
    CHECK_EQ(r.Find("dropped")->AsInt(), 0);
    r = log.Poll(5, 10);
    CHECK_EQ(r.Find("events")->Size(), size_t(0));
    CHECK_EQ(r.Find("next")->AsInt(), 5);
}

TEST(Control_ImageFiles) {
    // CRC-32 and Adler-32 of "123456789" (the standard check values).
    const uint8_t digits[] = {'1', '2', '3', '4', '5', '6', '7', '8', '9'};
    CHECK_EQ(Crc32(digits, 9), 0xcbf43926u);
    CHECK_EQ(Adler32(digits, 9), 0x091e01deu);
    // 2x2 RGB565: red, green / blue, white.
    const uint16_t px[4] = {0xf800, 0x07e0, 0x001f, 0xffff};
    const std::vector<uint8_t> rgb = Rgb565ToRgb(px, 2, 2);
    const std::vector<uint8_t> want = {255, 0, 0, 0, 255, 0, 0, 0, 255, 255, 255, 255};
    CHECK(rgb == want);
    const std::vector<uint8_t> png = EncodePng(rgb, 2, 2);
    CHECK(png.size() > 8 + 25 + 12 + 12);
    CHECK(png[0] == 0x89 && png[1] == 'P' && png[2] == 'N' && png[3] == 'G');
    // The IHDR chunk: length 13, the size, 8-bit RGB, and its CRC over type + data.
    CHECK(png[11] == 13 && png[12] == 'I' && png[15] == 'R');
    CHECK(png[19] == 2 && png[23] == 2 && png[24] == 8 && png[25] == 2);
    const uint32_t crc = uint32_t(png[29]) << 24 | uint32_t(png[30]) << 16 | uint32_t(png[31]) << 8 | png[32];
    CHECK_EQ(crc, Crc32(&png[12], 17));
    // The IDAT's zlib stream holds the scanlines stored: filter 0 then the row, twice.
    const size_t idat = 33;
    CHECK(png[idat + 4] == 'I' && png[idat + 7] == 'T');
    const uint8_t* z = &png[idat + 8];
    CHECK(z[0] == 0x78 && z[1] == 0x01 && z[2] == 1);  // header, one final stored block
    CHECK(z[3] == 14 && z[4] == 0 && z[5] == uint8_t(~14) && z[6] == 0xff);
    CHECK(z[7] == 0 && z[8] == 255 && z[14] == 0 && z[15] == 0 && z[17] == 255);
    // A frame large enough for several stored blocks.
    std::vector<uint8_t> big(size_t(800) * 600 * 3, 7);
    const std::vector<uint8_t> bigPng = EncodePng(big, 800, 600);
    CHECK(bigPng.size() > big.size() + 600);
    const std::vector<uint8_t> bmp = EncodeBmp(rgb, 2, 2);
    CHECK_EQ(bmp.size(), size_t(54 + 2 * 8));  // rows padded to 4 bytes
    CHECK(bmp[0] == 'B' && bmp[1] == 'M' && bmp[28] == 24);
    CHECK(bmp[54] == 255 && bmp[55] == 0 && bmp[56] == 0);  // bottom row first, BGR: blue
}

TEST(Control_Mcp) {
    std::string lastMethod;
    Json lastParams;
    McpServer s([&](const std::string& method, const Json& params, Json& result, std::string& error) {
        lastMethod = method;
        lastParams = params;
        if (method == "game.hero") {
            error = "h3_game error -32001: no game";
            return false;
        }
        result = Json::Object();
        result["day"] = 1;
        return true;
    });
    auto ask = [&](const char* line) {
        const std::optional<std::string> out = s.HandleLine(line);
        CHECK(out.has_value());
        return out ? P(out->c_str()) : Json();
    };
    Json r = ask(R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-03-26",
                    "capabilities":{},"clientInfo":{"name":"t","version":"1"}}})");
    CHECK((r.Find("result")->Find("protocolVersion")->AsString()) == (std::string("2025-03-26")));
    CHECK(r.Find("result")->Find("capabilities")->Has("tools"));
    CHECK((r.Find("result")->Find("serverInfo")->Find("name")->AsString()) == (std::string("h3_mcp")));
    CHECK(!s.HandleLine(R"({"jsonrpc":"2.0","method":"notifications/initialized"})").has_value());
    r = ask(R"({"jsonrpc":"2.0","id":2,"method":"tools/list"})");
    const Json& tools = *r.Find("result")->Find("tools");
    CHECK_EQ(tools.Size(), Methods().size());
    for (const Json& t : tools.Elements()) {
        CHECK(t.Find("name")->AsString().compare(0, 3, "h3_") == 0);
        CHECK(t.Find("inputSchema")->Find("type")->AsString() == "object");
    }
    r = ask(R"({"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"h3_game_date","arguments":{}}})");
    CHECK((lastMethod) == (std::string("game.date")));
    CHECK(!r.Find("result")->Find("isError")->AsBool());
    CHECK_EQ(r.Find("result")->Find("structuredContent")->Find("day")->AsInt(), 1);
    CHECK((r.Find("result")->Find("content")->At(0).Find("text")->AsString()) == (std::string(R"({"day":1})")));
    r = ask(R"({"jsonrpc":"2.0","id":4,"method":"tools/call","params":{"name":"h3_game_hero","arguments":{"id":7}}})");
    CHECK_EQ(lastParams.Find("id")->AsInt(), 7);
    CHECK(r.Find("result")->Find("isError")->AsBool());
    CHECK(r.Find("result")->Find("content")->At(0).Find("text")->AsString().find("no game") != std::string::npos);
    r = ask(R"({"jsonrpc":"2.0","id":5,"method":"tools/call","params":{"name":"h3_nope"}})");
    CHECK_EQ(r.Find("error")->Find("code")->AsInt(), kInvalidParams);
    r = ask(R"({"jsonrpc":"2.0","id":6,"method":"ping"})");
    CHECK(r.Find("result")->IsObject());
    r = ask(R"({"jsonrpc":"2.0","id":7,"method":"resources/list"})");
    CHECK_EQ(r.Find("error")->Find("code")->AsInt(), kMethodNotFound);
}

// The pipe on loopback: a server whose "game thread" answers from a dispatcher, a client calling it.
TEST(Control_Pipe) {
    const std::string name = test::TempName("h3_control_unit");
    constexpr int kPatient = 120000;  // ms: at Idle priority beside a full CPU five seconds are not enough
    PipeServer server;
    std::string error;
    CHECK(server.Start(name, &error));
    if (!server.Running()) return;
    // A second server on the same name is refused (FILE_FLAG_FIRST_PIPE_INSTANCE).
    PipeServer twin;
    CHECK(!twin.Start(name, &error));
    Dispatcher d;
    d.Register("game.date", [](const Json&) {
        Json r = Json::Object();
        r["day"] = 4;
        return r;
    });
    std::atomic<bool> stop{false};
    std::thread game([&] {
        while (!stop) {
            server.Service([&](const std::string& line) { return d.HandleLine(line); });
            Sleep(1);
        }
    });
    struct Joined {  // also where a call fails and the test ends early
        std::atomic<bool>& stop;
        std::thread& game;
        void Now() {
            stop = true;
            if (game.joinable()) game.join();
        }
        ~Joined() { Now(); }
    } joined{stop, game};
    PipeClient client;
    // The answer to a request; null (its Find gives nothing) when the call failed.
    const auto call = [&](const std::string& request, int64_t id) -> std::optional<Json> {
        std::string line;
        if (!client.Call(request, line, kPatient, &error)) {
            test::Fail(__FILE__, __LINE__, "the call " + std::to_string(id) + ": " + error);
            return std::nullopt;
        }
        std::optional<Json> answer = Json::Parse(line);
        const Json* got = answer && answer->IsObject() ? answer->Find("id") : nullptr;
        if (!got || got->AsInt() != id || !answer->Find("result")) {
            test::Fail(__FILE__, __LINE__, "the answer to " + std::to_string(id) + ": " + line.substr(0, 200));
            return std::nullopt;
        }
        return answer;
    };
    CHECK(client.Connect(name, kPatient, &error));
    std::optional<Json> answer = call(R"({"id":1,"method":"game.date"})", 1);
    if (!answer) return;
    CHECK_EQ(answer->Find("result")->Find("day")->AsInt(), 4);
    answer = call(R"({"id":2,"method":"api.version"})", 2);
    if (!answer) return;
    CHECK_EQ(answer->Find("result")->Find("version")->AsInt(), kApiVersion);
    // A large request (several pipe buffers) arrives whole.
    if (!call(R"({"id":3,"method":"game.date","params":{},"pad":")" + std::string(200000, 'x') + "\"}", 3)) return;
    // The client goes away and comes back: the server takes the next connection.
    client.Close();
    CHECK(client.Connect(name, kPatient, &error));
    if (!call(R"({"id":4,"method":"game.date"})", 4)) return;
    CHECK(server.Answered() >= 4);
    // No game thread: the call times out instead of hanging.
    joined.Now();
    std::string line;
    CHECK(!client.Call(R"({"id":5,"method":"game.date"})", line, 300, &error));
    CHECK(error.find("in time") != std::string::npos);
    server.Stop();
    CHECK(!client.Connect(name, 200, &error));
}

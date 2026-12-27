#include "app/control/api.h"

#include <algorithm>
#include <exception>

namespace app::control {

namespace {
constexpr const char* kNoParams = R"J({"type":"object","properties":{},"additionalProperties":false})J";
constexpr const char* kRect = R"J({"type":"object","properties":{
 "x":{"type":"integer","minimum":0,"description":"left column"},
 "y":{"type":"integer","minimum":0,"description":"top row"},
 "z":{"type":"integer","minimum":0,"maximum":1,"description":"level: 0 surface, 1 underground (default 0)"},
 "w":{"type":"integer","minimum":1,"maximum":256,"description":"width in cells (default 16)"},
 "h":{"type":"integer","minimum":1,"maximum":256,"description":"height in cells (default 16)"}},
 "required":["x","y"],"additionalProperties":false})J";
constexpr const char* kRectTyped = R"J({"type":"object","properties":{
 "x":{"type":"integer","minimum":0,"description":"left column"},
 "y":{"type":"integer","minimum":0,"description":"top row"},
 "z":{"type":"integer","minimum":0,"maximum":1,"description":"level: 0 surface, 1 underground (default 0)"},
 "w":{"type":"integer","minimum":1,"maximum":256,"description":"width in cells (default: the whole map)"},
 "h":{"type":"integer","minimum":1,"maximum":256,"description":"height in cells (default: the whole map)"},
 "type":{"type":"integer","description":"only objects of this object type (e.g. 34 hero, 98 town, 54 monster)"}},
 "additionalProperties":false})J";

const std::vector<MethodInfo> kMethods = {
    {"api.version", MethodKind::kQuery,
     "The control API's version, the program serving it and the names of its methods.", kNoParams},
    {"api.describe", MethodKind::kQuery,
     "Every method of the API with its kind (query / command), description and parameter schema.", kNoParams},
    {"game.date", MethodKind::kQuery,
     "The game's date: day 1..7, week 1..4, month and the day number since the start; whether a game is running.",
     kNoParams},
    {"game.players", MethodKind::kQuery,
     "The eight players: colour, human or computer, alive, resources (wood, mercury, ore, sulfur, crystal, gems, gold), "
     "daily income, their heroes and towns; which player's turn it is.",
     kNoParams},
    {"game.heroes", MethodKind::kQuery,
     "A summary of the players' heroes: id, name, owner, position, level, experience, movement, spell points, army. "
     "With 'player' only that player's heroes; with 'all' every hero of the game (unowned ones too: in taverns, "
     "prisons, not used).",
     R"J({"type":"object","properties":{
 "player":{"type":"integer","minimum":0,"maximum":7,"description":"only this player's heroes"},
 "all":{"type":"boolean","description":"every hero, owned or not"}},"additionalProperties":false})J"},
    {"game.hero", MethodKind::kQuery,
     "One hero in full: position, class, level, experience, primary and secondary skills, spell points, movement, army, "
     "equipped and backpack artifacts, known spells.",
     R"J({"type":"object","properties":{"id":{"type":"integer","minimum":0,"description":"hero id (0..155)"}},
 "required":["id"],"additionalProperties":false})J"},
    {"game.towns", MethodKind::kQuery,
     "A summary of every town: id, name, type, owner, position, the heroes in it. With 'player' only that player's.",
     R"J({"type":"object","properties":{
 "player":{"type":"integer","minimum":-1,"maximum":7,"description":"only this owner's towns (-1: neutral)"}},
 "additionalProperties":false})J"},
    {"game.town", MethodKind::kQuery,
     "One town in full: buildings built and buildable, garrison, creatures to recruit, mage guild spells, heroes.",
     R"J({"type":"object","properties":{"id":{"type":"integer","minimum":0,"description":"town id"}},
 "required":["id"],"additionalProperties":false})J"},
    {"map.info", MethodKind::kQuery,
     "The map: name, description, size, whether it has an underground level, difficulty, object and town counts.",
     kNoParams},
    {"map.cells", MethodKind::kQuery,
     "The cells of a rectangle (at most 16384 cells): terrain, river, road, the object type and subtype on the cell, "
     "the passability flags. Rows from top to bottom, each from left to right; then the players' heroes in the "
     "rectangle (the selected hero of a human's turn is lifted off its cell, as in the original).",
     kRect},
    {"map.objects", MethodKind::kQuery,
     "The map objects whose cell (the template's bottom right corner) lies in the rectangle (default the whole level): "
     "index, type, subtype, position, the template's DEF name.",
     kRectTyped},
    {"ui.screen", MethodKind::kQuery,
     "What the game shows: the screen (menu / adventure / town / battle), the game loop's phase, whether the game "
     "waits for input, the open windows (class, position, size) and the input steps still queued.",
     kNoParams},
    {"ui.screenshot", MethodKind::kQuery,
     "The presented frame (the screen's size, 800x600 by default) written to a file as PNG or BMP (by the extension, or 'format').",
     R"J({"type":"object","properties":{
 "path":{"type":"string","description":"the output file (absolute path, .png or .bmp)"},
 "format":{"type":"string","enum":["png","bmp"],"description":"overrides the extension"},
 "output":{"type":"boolean","description":"the picture as the graphics card gives it to the window (enlarged and smoothed; Direct3D 11 output only)"}},
 "required":["path"],"additionalProperties":false})J"},
    {"ui.record", MethodKind::kQuery,
     "Writes every frame the game shows from now on that differs from the one before into a folder that exists, as "
     "f00000.bmp, f00001.bmp, ... (what flashes between two screenshots); an empty folder name stops and says how many "
     "were written.",
     R"J({"type":"object","properties":{
 "folder":{"type":"string","description":"the folder (absolute path); empty: stop"}},
 "required":["folder"],"additionalProperties":false})J"},
    {"replay.branches", MethodKind::kQuery,
     "The recording of the running game: the ends of its tree of saves (an attempt that was loaded over is such an end), each with the "
     "save's id, name, day, date (seconds since 1970), the actions from the start, the bytes only it takes, and whether the game goes on from it.",
     kNoParams},
    {"replay.clean", MethodKind::kCommand,
     "Takes attempts out of the running game's recording: 'remove' names ends of the tree by their ids (replay.branches), or 'keep' the "
     "saves whose ways are all that stays; what is being played now always stays. Without dryRun false it only says what would go. Saved "
     "games (.GM1) are never touched. An end another save depends on is refused.",
     R"J({"type":"object","properties":{
 "remove":{"type":"array","items":{"type":"integer"},"maxItems":1000},
 "keep":{"type":"array","items":{"type":"integer"},"maxItems":1000},
 "dryRun":{"type":"boolean","description":"default true"}},"additionalProperties":false})J"},
    {"events.poll", MethodKind::kQuery,
     "The game events after sequence number 'since' (turn started, day started, battle started / ended, dialog "
     "opened, window opened / closed, phase changed, game started / ended). The answer's 'next' is the 'since' of "
     "the next poll. The game keeps the last 1000 events.",
     R"J({"type":"object","properties":{
 "since":{"type":"integer","minimum":0,"description":"the last sequence number seen (default 0: all kept)"},
 "max":{"type":"integer","minimum":1,"maximum":1000,"description":"at most this many events (default 100)"}},
 "additionalProperties":false})J"},
    {"input.click", MethodKind::kCommand,
     "A mouse click at a screen point (coordinates of the presented frame), as a player's click: queued and given to the game when "
     "it has taken the earlier input.",
     R"J({"type":"object","properties":{
 "x":{"type":"integer","minimum":0,"maximum":3999},"y":{"type":"integer","minimum":0,"maximum":3999},
 "button":{"type":"string","enum":["left","right"],"description":"default left"},
 "press":{"type":"string","enum":["click","double","down","up"],"description":"double: the left button twice, as a double click of the mouse; right button only: down keeps it held (a quick view stays up) until up; default click"}},
 "required":["x","y"],"additionalProperties":false})J"},
    {"input.move", MethodKind::kCommand, "The mouse moved to a screen point (queued like a click).",
     R"J({"type":"object","properties":{
 "x":{"type":"integer","minimum":0,"maximum":3999},"y":{"type":"integer","minimum":0,"maximum":3999}},
 "required":["x","y"],"additionalProperties":false})J"},
    {"input.key", MethodKind::kCommand,
     "A key pressed and released, as a player's key: a scan code (e.g. 0x1c Enter, 0x01 Esc, 0x12 E) or a name "
     "(a letter, a digit, enter, esc, space, tab, backspace, up, down, left, right, f1..f12).",
     R"J({"type":"object","properties":{
 "key":{"description":"scan code (integer) or key name (string)"}},"required":["key"],"additionalProperties":false})J"},
    {"input.hold", MethodKind::kCommand,
     "Keys held down from now on, until the next input.hold (queued like a click): shift, ctrl, alt and at most one "
     "letter; an empty list lets them go. The clicks and keys after it come with them held.",
     R"J({"type":"object","properties":{"keys":{"type":"array","items":{"type":"string"},"maxItems":4}},
 "required":["keys"],"additionalProperties":false})J"},
    {"input.wait", MethodKind::kCommand,
     "A pause in the queued input (milliseconds): the next queued step waits this long.",
     R"J({"type":"object","properties":{"ms":{"type":"integer","minimum":0,"maximum":60000}},
 "required":["ms"],"additionalProperties":false})J"},
    {"input.menu", MethodKind::kCommand,
     "A command of the window's menu bar (WM_COMMAND id), as when a player picks it.",
     R"J({"type":"object","properties":{"id":{"type":"integer","minimum":0,"maximum":65535}},
 "required":["id"],"additionalProperties":false})J"},
    {"game.end_turn", MethodKind::kCommand,
     "Ends the local human player's turn the way a player does it: the adventure screen's End Turn key (E). The game "
     "may ask to confirm (heroes can still move): answer with input.key enter. Only on the adventure screen while it "
     "waits for input.",
     kNoParams},
    // --- the AI player's methods (play_control.h): "look" reads, "play" gives orders through the input ---
    {"look.state", MethodKind::kQuery,
     "The game in short: what it waits for ('ready': map, battle, battle_target, window, busy), the day, the local "
     "player's resources, heroes and towns.", kNoParams},
    {"look.window", MethodKind::kQuery,
     "The front window's widgets: id (for play.click), kind, text, help, rectangle, disabled, on (a check box). The plain "
     "pictures only with 'all'.",
     R"J({"type":"object","properties":{"all":{"type":"boolean"}},"additionalProperties":false})J"},
    {"look.battle", MethodKind::kQuery,
     "The battle on the screen: both sides' stacks (id a letter, A.. the attacker's, a.. the defender's), the field's "
     "17 x 11 hexes as text (hex = row * 17 + column), the order of the coming moves ('|' a new round), the acting "
     "hero's combat spells.", kNoParams},
    {"look.battle_orders", MethodKind::kQuery,
     "What a stack can do: the hexes it can move to, its targets with the damage and the kills the hint shows, the "
     "answer's damage, the hexes an attack can come from. The acting stack, or 'stack' (any letter of look.battle, "
     "the enemy's too: as if it were its turn now).",
     R"J({"type":"object","properties":{"stack":{"type":"string"}},"additionalProperties":false})J"},
    {"look.battle_search", MethodKind::kQuery,
     "Thinks 'ms' about the acting stack's order: copies of the battle played on by the rules, the enemy by the "
     "original's computer, the dice from 'seed' and not the game's. 'spells': what the hero may cast, down to "
     "'manaFloor' points; 'casts', 'moves': the only hexes to aim and move at; 'loss': how bad losses are; 'weights' and 'start': per stack of ours "
     "a unit's worth and the count at the start; 'computer': how often the computer plays for us in the rest. 'place': per stack of ours the cell it starts at in the copies (-1: its own); 'hold': the rest is played standing still (1) or waiting first and striking out from there (2). 'plan': the burning tactic (battle_lab.h) judged by 'plays' plays; 'then': 1: past the plan the computer plays for us; 'own': 1: the computer's choice is not offered as an order. 'next': 'states' counts the stacks at the plays' end, which is our next turn (1) or after 'rounds' (2). "
     "plays.",
     R"J({"type":"object","properties":{"ms":{"type":"integer"},"seed":{"type":"integer"},"spells":{"type":"array","items":{"type":"integer"}},"manaFloor":{"type":"integer"},"casts":{"type":"array","items":{"type":"integer"}},"moves":{"type":"array","items":{"type":"integer"}},"plan":{"type":"array","items":{"type":"integer"}},"plays":{"type":"integer"},"loss":{"type":"number"},"weights":{"type":"array","items":{"type":"number"}},"start":{"type":"array","items":{"type":"integer"}},"computer":{"type":"number"},"rounds":{"type":"integer"},"explore":{"type":"number"},"place":{"type":"array","items":{"type":"integer"}},"hold":{"type":"integer"},"next":{"type":"integer"},"own":{"type":"integer"},"then":{"type":"integer"}},"additionalProperties":false})J"},
    {"look.objects", MethodKind::kQuery,
     "The map's objects at their entrances in a rectangle, with what the map's data say of them (guards, contents, "
     "texts, quests). With 'maxCost' only those the selected hero reaches for that many movement points, with their "
     "cost.",
     R"J({"type":"object","properties":{"x":{"type":"integer","minimum":0},"y":{"type":"integer","minimum":0},
 "z":{"type":"integer","minimum":0,"maximum":1},"w":{"type":"integer","minimum":1},"h":{"type":"integer","minimum":1},
 "type":{"type":"integer"},"maxCost":{"type":"integer","minimum":0},"max":{"type":"integer","minimum":1}},
 "additionalProperties":false})J"},
    {"look.path", MethodKind::kQuery,
     "The selected hero's way to a cell: its cost, the days (0: today) and the cells.",
     R"J({"type":"object","properties":{"x":{"type":"integer","minimum":0},"y":{"type":"integer","minimum":0},
 "z":{"type":"integer","minimum":0,"maximum":1}},"required":["x","y","z"],"additionalProperties":false})J"},
    {"look.texts", MethodKind::kQuery, "The map's description, its timed events and its rumours.", kNoParams},
    {"play.result", MethodKind::kQuery,
     "How an action went: 'running', or 'done', 'no_effect' (nothing the player sees changed), 'failed' with the "
     "reason, 'timeout'; with what changed and what the game said meanwhile.",
     R"J({"type":"object","properties":{"action":{"type":"integer"}},"required":["action"],
 "additionalProperties":false})J"},
    {"play.select", MethodKind::kCommand, "Selects one of the player's heroes in the list. Answers {action}.",
     R"J({"type":"object","properties":{"why":{"type":"string"},"hero":{"type":"integer","minimum":0}},"required":["hero"],
 "additionalProperties":false})J"},
    {"play.go", MethodKind::kCommand,
     "Sends a hero (the selected one, or 'hero') to a cell with the mouse. It stops where the way ends today, at an "
     "event or before a fight; the result says where it stands. Answers {action}.",
     R"J({"type":"object","properties":{"why":{"type":"string"},"x":{"type":"integer","minimum":0},"y":{"type":"integer","minimum":0},
 "z":{"type":"integer","minimum":0,"maximum":1},"hero":{"type":"integer","minimum":0}},"required":["x","y","z"],
 "additionalProperties":false})J"},
    {"play.click", MethodKind::kCommand,
     "A click on a widget of the front window by its id (look.window), or at a point of its canvas. Answers {action}.",
     R"J({"type":"object","properties":{"why":{"type":"string"},"widget":{"type":"integer"},"x":{"type":"integer"},"y":{"type":"integer"},
 "right":{"type":"boolean"}},"additionalProperties":false})J"},
    {"play.answer", MethodKind::kCommand,
     "A dialog's button: yes (or OK), or no (or cancel). Answers {action}.",
     R"J({"type":"object","properties":{"why":{"type":"string"},"yes":{"type":"boolean"}},"required":["yes"],"additionalProperties":false})J"},
    {"play.key", MethodKind::kCommand, "A key (as input.key), with its effect reported. Answers {action}.",
     R"J({"type":"object","properties":{
 "why":{"type":"string"},"key":{"description":"scan code (integer) or key name (string)"}},"required":["key"],"additionalProperties":false})J"},
    {"play.exchange", MethodKind::kCommand,
     "In a town with a hero in the garrison and another at the gates: opens the window of their meeting (the key E, our mod's "
     "\"Heroes' exchange in towns\"), where they exchange troops, artifacts and war machines by play.click. Escape closes it. "
     "Refused with the reason when it cannot be. Answers {action}.",
     R"J({"type":"object","properties":{"why":{"type":"string"}},"additionalProperties":false})J"},
    {"play.end_turn", MethodKind::kCommand,
     "Ends the turn (the End Turn key) and waits until the player is asked something again: a question, a battle, the "
     "next turn. Answers {action}.", R"J({"type":"object","properties":{"why":{"type":"string"}},"additionalProperties":false})J"},
    {"play.battle", MethodKind::kCommand,
     "An order in the battle: move {hex}; attack {hex, from}; shoot, heal, bombard, creature_spell {hex}; cast {spell, "
     "hex, hex2 for the second target}; wait; defend; auto {rounds, or to the end}; end_tactics; retreat; surrender. "
     "Refused when a click there would do something else. Answers {action}.",
     R"J({"type":"object","properties":{"why":{"type":"string"},"order":{"type":"string","enum":["move","attack","shoot","heal","bombard",
 "creature_spell","cast","wait","defend","auto","end_tactics","retreat","surrender"]},
 "hex":{"type":"integer","minimum":0,"maximum":186},"from":{"type":"integer","minimum":0,"maximum":186},
 "hex2":{"type":"integer","minimum":0,"maximum":186},"spell":{"type":"integer","minimum":0},
 "rounds":{"type":"integer","minimum":1}},"required":["order"],"additionalProperties":false})J"},
    {"play.note", MethodKind::kCommand,
     "A thought about the whole turn or battle, written into the game's recording (--record). Every other play.* order "
     "takes 'why', the player's reason, which is written beside the order.",
     R"J({"type":"object","properties":{"text":{"type":"string"}},"required":["text"],"additionalProperties":false})J"},
    {"app.quit", MethodKind::kCommand, "Closes h3_game at once (no save, no question), as the script's quit.",
     kNoParams},
};

const char* TypeName(Json::Type t) {
    switch (t) {
    case Json::Type::kNull: return "null";
    case Json::Type::kBool: return "boolean";
    case Json::Type::kNumber: return "number";
    case Json::Type::kString: return "string";
    case Json::Type::kArray: return "array";
    case Json::Type::kObject: return "object";
    }
    return "?";
}

bool TypeMatches(const std::string& want, const Json& v) {
    if (want == "integer") return v.IsInteger();
    if (want == "number") return v.IsNumber();
    if (want == "string") return v.IsString();
    if (want == "boolean") return v.IsBool();
    if (want == "array") return v.IsArray();
    if (want == "object") return v.IsObject();
    if (want == "null") return v.IsNull();
    return true;
}
}  // namespace

const std::vector<MethodInfo>& Methods() { return kMethods; }

const MethodInfo* FindMethod(const std::string& name) {
    for (const MethodInfo& m : kMethods)
        if (name == m.name) return &m;
    return nullptr;
}

std::string ToolName(const std::string& method) {
    std::string t = "h3_" + method;
    std::replace(t.begin(), t.end(), '.', '_');
    return t;
}

std::string MethodOfTool(const std::string& tool) {
    for (const MethodInfo& m : kMethods)
        if (ToolName(m.name) == tool) return m.name;
    return "";
}

std::string ValidateParams(const Json& schema, const Json& params) {
    if (!params.IsObject()) return std::string("params must be an object, not ") + TypeName(params.type());
    const Json* props = schema.Find("properties");
    if (const Json* req = schema.Find("required"))
        for (const Json& r : req->Elements())
            if (!params.Has(r.AsString())) return "missing parameter '" + r.AsString() + "'";
    const Json* extra = schema.Find("additionalProperties");
    for (const auto& m : params.Members()) {
        const Json* p = props ? props->Find(m.first) : nullptr;
        if (!p) {
            if (extra && extra->IsBool() && !extra->AsBool()) return "unknown parameter '" + m.first + "'";
            continue;
        }
        const Json& v = m.second;
        if (const Json* t = p->Find("type")) {
            if (!TypeMatches(t->AsString(), v))
                return "parameter '" + m.first + "' must be " + (t->AsString() == "integer" ? "an " : "a ") +
                       t->AsString();
        }
        if (const Json* e = p->Find("enum")) {
            bool found = false;
            for (const Json& option : e->Elements()) found = found || option == v;
            if (!found) return "parameter '" + m.first + "' has a value outside its list";
        }
        if (v.IsNumber()) {
            if (const Json* lo = p->Find("minimum"))
                if (v.AsDouble() < lo->AsDouble()) return "parameter '" + m.first + "' is below " + lo->Dump();
            if (const Json* hi = p->Find("maximum"))
                if (v.AsDouble() > hi->AsDouble()) return "parameter '" + m.first + "' is above " + hi->Dump();
        }
    }
    return "";
}

uint64_t EventLog::Add(const std::string& type, Json data) {
    const uint64_t seq = next_++;
    Json e = Json::Object();
    e["seq"] = static_cast<unsigned long long>(seq);
    e["type"] = type;
    e["data"] = std::move(data);
    events_.push_back(std::move(e));
    while (events_.size() > capacity_) events_.pop_front();
    return seq;
}

Json EventLog::Poll(uint64_t since, size_t max) const {
    Json r = Json::Object();
    Json& list = r["events"] = Json::Array();
    uint64_t last = since;
    const uint64_t oldest = events_.empty() ? next_ : uint64_t(events_.front().Find("seq")->AsInt());
    for (const Json& e : events_) {
        const uint64_t seq = uint64_t(e.Find("seq")->AsInt());
        if (seq <= since) continue;
        if (list.Size() >= max) break;
        list.Push(e);
        last = seq;
    }
    r["next"] = static_cast<unsigned long long>(last);
    r["dropped"] = static_cast<unsigned long long>(oldest > since + 1 ? oldest - since - 1 : 0);
    return r;
}

Json MakeResult(const Json& id, Json result) {
    Json r = Json::Object();
    r["jsonrpc"] = "2.0";
    r["id"] = id;
    r["result"] = std::move(result);
    return r;
}

Json MakeError(const Json& id, int code, const std::string& message) {
    Json r = Json::Object();
    r["jsonrpc"] = "2.0";
    r["id"] = id;
    Json& e = r["error"];
    e["code"] = code;
    e["message"] = message;
    return r;
}

Dispatcher::Dispatcher() {
    for (const MethodInfo& m : kMethods) {
        std::optional<Json> s = Json::Parse(m.params);
        schemas_[m.name] = s ? *s : Json::Object();
    }
    // The two methods every server answers the same way.
    Register("api.version", [](const Json&) {
        Json r = Json::Object();
        r["version"] = kApiVersion;
        r["server"] = "h3_game";
        Json& names = r["methods"] = Json::Array();
        for (const MethodInfo& m : kMethods) names.Push(m.name);
        return r;
    });
    Register("api.describe", [this](const Json&) {
        Json r = Json::Object();
        r["version"] = kApiVersion;
        Json& list = r["methods"] = Json::Array();
        for (const MethodInfo& m : kMethods) {
            Json e = Json::Object();
            e["name"] = m.name;
            e["kind"] = m.kind == MethodKind::kQuery ? "query" : "command";
            e["description"] = m.description;
            e["params"] = schemas_[m.name];
            e["available"] = Registered(m.name);
            list.Push(std::move(e));
        }
        return r;
    });
}

bool Dispatcher::Register(const std::string& method, Handler h) {
    if (!FindMethod(method)) return false;
    handlers_[method] = std::move(h);
    return true;
}

Json Dispatcher::Call(const std::string& method, const Json& params) {
    auto it = handlers_.find(method);
    if (it == handlers_.end()) {
        if (FindMethod(method)) throw ApiError{kNotAvailable, "method '" + method + "' is not served here"};
        throw ApiError{kMethodNotFound, "no method '" + method + "'"};
    }
    const Json p = params.IsNull() ? Json::Object() : params;
    const std::string why = ValidateParams(schemas_[method], p);
    if (!why.empty()) throw ApiError{kInvalidParams, why};
    return it->second(p);
}

Json Dispatcher::HandleRequest(const Json& request) {
    Json id;
    if (!request.IsObject()) return MakeError(id, kInvalidRequest, "a request is an object");
    if (const Json* i = request.Find("id")) id = *i;
    const Json* method = request.Find("method");
    if (!method || !method->IsString()) return MakeError(id, kInvalidRequest, "a request names its 'method'");
    const Json* params = request.Find("params");
    try {
        return MakeResult(id, Call(method->AsString(), params ? *params : Json()));
    } catch (const ApiError& e) {
        return MakeError(id, e.code, e.message);
    } catch (const std::exception& e) {
        return MakeError(id, kInternalError, e.what());
    }
}

std::string Dispatcher::HandleLine(const std::string& line) {
    std::string error;
    const std::optional<Json> request = Json::Parse(line, &error);
    if (!request) return MakeError(Json(), kParseError, error).Dump();
    return HandleRequest(*request).Dump();
}

}  // namespace app::control

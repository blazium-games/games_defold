#include "blazium_bind.h"

#include <dmsdk/script/script.h>

#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

namespace {

int g_failures = 0;

void expect(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL " << message << "\n";
        ++g_failures;
    }
}

std::string call_lua_fn(lua_State& L, const std::string& subtable, const std::string& method,
                        const std::vector<MockLuaValue>& args) {
    MockLuaValue& root = L.globals["blazium"];
    MockLuaValue* tbl = root.table->find(subtable);
    MockLuaValue* fn = tbl && tbl->table ? tbl->table->find(method) : nullptr;
    if (!fn || fn->type != LUA_TFUNCTION || !fn->fn) {
        return "";
    }
    L.stack = args;
    L.current_upvalues = fn->upvalues;
    const int nret = fn->fn(&L);
    std::string out;
    if (nret >= 1 && !L.stack.empty() && L.stack.back().type == LUA_TSTRING) {
        out = L.stack.back().str;
    }
    L.stack.clear();
    L.current_upvalues.clear();
    return out;
}

} // namespace

int main() {
    const auto temp_dir = std::filesystem::temp_directory_path() / ("blazium_defold_lua_test_" + blazium::new_random_hex32());
    std::error_code ec;
    std::filesystem::remove_all(temp_dir, ec);

    std::vector<blazium::HttpRequest> sent;
    blazium::Client client([&](const blazium::HttpRequest& req) {
        sent.push_back(req);
        blazium::HttpResponse resp;
        resp.status = 202;
        resp.body = "{\"count\":4,\"rejected\":[]}";
        return resp;
    });

    lua_State L;
    BlaziumGames_SetRuntime(&client, nullptr, false);
    BlaziumGames_Register(&L);

    // 1. Configure analytics with a native Lua table (NO JSON string!)
    MockLuaValue cfg = MockLuaValue::make_table();
    cfg.table->set(MockLuaValue::make_str("storage_dir"), MockLuaValue::make_str(temp_dir.string()));
    cfg.table->set(MockLuaValue::make_str("app_id"), MockLuaValue::make_str("11111111-1111-4111-8111-111111111111"));
    cfg.table->set(MockLuaValue::make_str("build_id"), MockLuaValue::make_str("defold-build-7"));
    const std::string cfg_res = call_lua_fn(L, "games", "configure_analytics", {cfg});
    expect(cfg_res.find("\"ok\":true") != std::string::npos, "configure_analytics accepts Lua table");

    // 2. Grant consent with a native Lua boolean
    const std::string consent_res = call_lua_fn(L, "games", "set_consent", {MockLuaValue::make_bool(true)});
    expect(consent_res.find("\"consent\":\"granted\"") != std::string::npos, "set_consent accepts native Lua boolean");

    // 3. Call level_complete with a native Lua table
    MockLuaValue lvl = MockLuaValue::make_table();
    lvl.table->set(MockLuaValue::make_str("level"), MockLuaValue::make_str("world-1-boss"));
    lvl.table->set(MockLuaValue::make_str("score"), MockLuaValue::make_num(4200));
    lvl.table->set(MockLuaValue::make_str("seconds"), MockLuaValue::make_num(38));
    const std::string lvl_res = call_lua_fn(L, "games", "level_complete", {lvl});
    expect(lvl_res.find("\"queued\":true") != std::string::npos, "level_complete accepts Lua table and queues");

    // 4. Call track("boss_killed", { boss = "dragon", tags = { "fire", "raid" } })
    MockLuaValue fields = MockLuaValue::make_table();
    fields.table->set(MockLuaValue::make_str("boss"), MockLuaValue::make_str("dragon"));
    MockLuaValue tags = MockLuaValue::make_table();
    tags.table->set(MockLuaValue::make_num(1), MockLuaValue::make_str("fire"));
    tags.table->set(MockLuaValue::make_num(2), MockLuaValue::make_str("raid"));
    fields.table->set(MockLuaValue::make_str("tags"), tags);
    const std::string track_res = call_lua_fn(L, "games", "track", {MockLuaValue::make_str("boss_killed"), fields});
    expect(track_res.find("\"queued\":true") != std::string::npos, "track accepts (string, Lua table) with array");

    // 5. Call queue_event with a Lua table AND with legacy JSON string
    MockLuaValue qev = MockLuaValue::make_table();
    qev.table->set(MockLuaValue::make_str("event"), MockLuaValue::make_str("item_used"));
    qev.table->set(MockLuaValue::make_str("item_id"), MockLuaValue::make_str("potion"));
    qev.table->set(MockLuaValue::make_str("amount"), MockLuaValue::make_num(2));
    expect(call_lua_fn(L, "games", "queue_event", {qev}).find("\"queued\":true") != std::string::npos,
           "queue_event accepts Lua table");
    expect(call_lua_fn(L, "games", "queue_event", {MockLuaValue::make_str("{\"event\":\"legacy_ev\",\"n\":1}")})
               .find("\"queued\":true") != std::string::npos,
           "queue_event keeps backward-compatible JSON string support");
    expect(sent.empty(), "queued Lua events wait for flush rather than firing immediately");

    // 6. Native Lua launch milestone helpers (boot_ok, first_input, quit)
    expect(call_lua_fn(L, "games", "boot_ok", {MockLuaValue::make_num(280)})
               .find("\"queued\":true") != std::string::npos,
           "boot_ok accepts numeric ms from Lua");
    expect(call_lua_fn(L, "games", "first_input", {MockLuaValue::make_num(840)})
               .find("\"queued\":true") != std::string::npos,
           "first_input accepts numeric ms from Lua");
    expect(call_lua_fn(L, "games", "quit", {})
               .find("\"queued\":true") != std::string::npos,
           "quit queues from Lua");

    // 7. Native Lua string for set_player_group
    expect(call_lua_fn(L, "games", "set_player_group", {MockLuaValue::make_str("group_alpha")})
               .find("\"group_alpha\"") != std::string::npos,
           "set_player_group accepts plain Lua string");

    // 8. Flush and inspect exact JSON sent to /public/events
    const std::string flush_res = call_lua_fn(L, "games", "flush", {});
    expect(flush_res.find("\"sent\":7") != std::string::npos, "flush sends all 7 queued Lua events");
    expect(sent.size() == 1, "all 7 events delivered in one batch");
    if (!sent.empty()) {
        expect(sent[0].url == "https://api.blazium.online/api/v1/public/events", "batch targets /public/events");
        expect(sent[0].headers["X-App-Id"] == "11111111-1111-4111-8111-111111111111", "X-App-Id header set");
        expect(sent[0].headers["X-Build-Id"] == "defold-build-7", "X-Build-Id header set");
        expect(sent[0].body.find("\"level\":\"world-1-boss\"") != std::string::npos, "Lua table level preserved");
        expect(sent[0].body.find("\"score\":4200") != std::string::npos, "Lua table number preserved");
        expect(sent[0].body.find("\"boss\":\"dragon\"") != std::string::npos, "track fields serialized");
        expect(sent[0].body.find("[\"fire\",\"raid\"]") != std::string::npos, "Lua array serialized as JSON array");
        expect(sent[0].body.find("\"item_id\":\"potion\"") != std::string::npos, "queue_event Lua table serialized");
        expect(sent[0].body.find("\"legacy_ev\"") != std::string::npos, "legacy JSON string still works");
        expect(sent[0].body.find("\"boot_ok\"") != std::string::npos && sent[0].body.find("\"ms\":280") != std::string::npos, "Lua boot_ok serialized");
        expect(sent[0].body.find("\"first_input\"") != std::string::npos && sent[0].body.find("\"ms\":840") != std::string::npos, "Lua first_input serialized");
        expect(sent[0].body.find("\"quit\"") != std::string::npos, "Lua quit serialized");
    }

    // blazium.sapi: a table starts a call, its number asks for the answer.
    {
        blazium::HttpRequest got;
        client.set_http([&](const blazium::HttpRequest& call, std::function<void(const blazium::HttpResponse&)> done) {
            got = call;
            blazium::HttpResponse answer;
            answer.status = 200;
            answer.body = "{\"best\":7}";
            done(answer);
            return true;
        });
        const std::string started = call_lua_fn(L, "sapi", "invoke", {MockLuaValue::make_str("{\"logic\":\"best\",\"anonymous\":true}")});
        expect(started.find("\"pending\":true,\"id\":1") != std::string::npos, "invoke returns at once");
        expect(got.url == "https://sapi.blazium.online/v1/11111111-1111-4111-8111-111111111111/best", "the call names the game and the logic");
        client.update(1700000000000LL);
        const std::string result = call_lua_fn(L, "sapi", "result", {MockLuaValue::make_num(1)});
        expect(result.find("\"body\":{\"best\":7}") != std::string::npos, "result takes the number of the call");
        client.set_http(blazium::HttpStart());
    }

    // blazium.set_listener keeps the function of the game.
    {
        static std::vector<std::string> heard;
        static MockLuaValue other;
        const auto set_listener = [&](std::vector<MockLuaValue> args) {
            const MockLuaValue fn = *L.globals["blazium"].table->find("set_listener");
            const auto stack = L.stack;
            L.stack = std::move(args);
            fn.fn(&L);
            const std::string out = L.stack.back().str;
            L.stack = stack;
            return out;
        };
        const auto function = [](lua_CFunction fn) {
            MockLuaValue v;
            v.type = LUA_TFUNCTION;
            v.fn = fn;
            return v;
        };
        const auto first = function([](lua_State* S) {
            heard.push_back(std::string("first ") + lua_tostring(S, 1) + " " + lua_tostring(S, 2) + " " + lua_tostring(S, 3));
            return 0;
        });
        expect(set_listener({MockLuaValue::make_str("no function")}).find("BAD_REQUEST") != std::string::npos, "a listener is a function");
        expect(set_listener({first}).find("\"ok\":true") != std::string::npos && mock_callbacks == 1, "the function is kept");
        client.emit("focus.lost", "{}");
        expect(heard.size() == 1 && heard[0] == "first self focus.lost {}", "it gets self, the event and its data");
        client.emit_later("lobby.message", "{\"op\":\"chat\"}");
        expect(heard.size() == 1, "a message of the page waits for the next frame");
        client.update(1700000000000LL);
        expect(heard.size() == 2 && heard[1] == "first self lobby.message {\"op\":\"chat\"}", "then it comes");
        client.emit("no.such.event", "{}");
        expect(heard.size() == 2, "unknown events do not come");

        // A listener that replaces itself twice while it runs.
        other = first;
        const auto replacing = function([](lua_State* S) {
            heard.push_back("replacing");
            const MockLuaValue fn = *S->globals["blazium"].table->find("set_listener");
            for (int i = 0; i < 2; ++i) {
                S->stack = {other};
                fn.fn(S);
            }
            return 0;
        });
        set_listener({replacing});
        expect(mock_callbacks == 1, "one listener at a time");
        client.emit("focus.gained", "{}");
        client.emit("focus.lost", "{}");
        expect(heard.size() == 4 && heard[2] == "replacing" && heard[3] == "first self focus.lost {}" && mock_callbacks == 1, "the new one goes on, nothing stays behind");

        set_listener({MockLuaValue::make_nil()});
        client.emit("focus.lost", "{}");
        expect(heard.size() == 4 && mock_callbacks == 0, "nil takes it away");
        set_listener({first});
        BlaziumGames_SetRuntime(nullptr, nullptr, false);
        expect(mock_callbacks == 0, "the end of the game takes it away");
        expect(set_listener({first}).find("NO_HOST") != std::string::npos && mock_callbacks == 0, "no listener without the extension");
        client.emit("focus.lost", "{}");
        expect(heard.size() == 4, "and it is not called any more");
    }

    // Browser requests are bound to the page supplied by the extension.
    struct TestPage : public blazium::Host {
        std::string target;
        bool has_blazium() const override { return true; }
        blazium::Result godot_call(const std::string&, const std::string&) override { return {}; }
        blazium::Result post_token(const std::string& url, const std::string&) override {
            target = url;
            return {};
        }
    } page;
    const auto request = [&]() {
        page.target.clear();
        call_lua_fn(L, "games", "request_scoped_token", {MockLuaValue::make_str(
            "{\"audience\":\"sapi\",\"origin\":\"https://other.play.blazium.online\"}")});
        return page.target;
    };
    BlaziumGames_SetRuntime(&client, &page, true, "https://game.play.blazium.online");
    expect(request() == "https://game.play.blazium.online/blazium/token", "Lua cannot change the play origin");
    BlaziumGames_SetRuntime(&client, &page, true, "https://123456789012345678.discordsays.com");
    expect(request() == "https://123456789012345678.discordsays.com/.proxy/blazium/token", "same Discord activity");
    for (const char* origin : { "", "https://example.org", "https://game.play.blazium.online.example.org",
                                "https://example.org/path.play.blazium.online", "http://game.play.blazium.online",
                                "https://play.blazium.online", "https://test.discordsays.com", "https://123.discordsays.com" }) {
        BlaziumGames_SetRuntime(&client, &page, true, origin);
        expect(request().empty(), "no token request from an unrecognized host");
    }
    BlaziumGames_SetRuntime(&client, &page, true);
    expect(request().empty(), "no origin carried over when the runtime restarts");
    BlaziumGames_SetRuntime(nullptr, nullptr, false);
    std::filesystem::remove_all(temp_dir, ec);

    if (g_failures != 0) {
        std::cerr << g_failures << " failure(s)\n";
        return EXIT_FAILURE;
    }
    std::cout << "blazium lua bind tests passed\n";
    return EXIT_SUCCESS;
}

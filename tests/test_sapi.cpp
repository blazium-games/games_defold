// The Scripted API on desktop and phones: a call returns at once, update() sends it and takes the answer.
#include "core/blazium_api.hpp"

#include <cstdlib>
#include <deque>
#include <functional>
#include <iostream>
#include <string>
#include <vector>

namespace {

const std::string kGame = "11111111-1111-4111-8111-111111111111";
const std::string kLogic = "https://sapi.blazium.online/v1/" + kGame + "/";
const std::string kTokens = "https://api.blazium.online/api/v1/private/games/" + kGame + "/tokens";
constexpr int64_t kStart = 1700000000000LL;

int g_failures = 0;

void expect(bool condition, const std::string& message) {
    if (!condition) {
        std::cerr << "FAIL " << message << "\n";
        ++g_failures;
    }
}

bool has(const std::string& text, const std::string& part) {
    return text.find(part) != std::string::npos;
}

blazium::HttpResponse answer(int status, const std::string& body, int original = 0, int retry_after = 0) {
    blazium::HttpResponse out;
    out.status = status;
    out.body = body;
    out.original_status = original;
    out.retry_after_seconds = retry_after;
    return out;
}

// A client with a sender like the one of the engine: it takes the request, the answer comes later.
struct Game {
    blazium::Client client;
    std::vector<blazium::HttpRequest> sent;
    std::vector<std::function<void(const blazium::HttpResponse&)>> waiting;
    int64_t now = kStart;

    explicit Game(bool signed_in = true) {
        client.set_http([this](const blazium::HttpRequest& request, std::function<void(const blazium::HttpResponse&)> done) {
            sent.push_back(request);
            waiting.push_back(std::move(done));
            return true;
        });
        if (signed_in) {
            sign_in("login-1");
        }
    }

    blazium::Result call(const char* table, const char* name, const std::string& args) {
        blazium::CallInput in;
        in.table = table;
        in.name = name;
        in.args_json = args;
        in.now_ms = now;
        return client.call(in, nullptr);
    }
    void sign_in(const std::string& login) {
        call("games", "restore_session", "{\"token\":\"" + login + "\",\"game_uid\":\"" + kGame + "\"}");
    }
    blazium::Result result(int id = 1) { return call("sapi", "result", "{\"id\":" + std::to_string(id) + "}"); }
    bool pending(int id = 1) {
        const blazium::Result out = result(id);
        return out.ok && has(out.data_json, "\"pending\":true");
    }
    // Answers the last request.
    void reply(const blazium::HttpResponse& response) {
        waiting.back()(response);
        client.update(now);
    }
    void token(const std::string& token) {
        expect(sent.back().url == kTokens, "asks the service for a token");
        reply(answer(200, "{\"success\":true,\"data\":{\"ok\":true,\"token\":\"" + token + "\",\"expires_in\":600}}"));
    }
    void wait(int64_t ms) {
        now += ms;
        client.update(now);
    }
};

void a_signed_in_call() {
    Game game;
    const blazium::Result started = game.call("sapi", "invoke", "{\"logic\":\"submit_score\",\"body\":{\"score\":1200},\"channel\":\"Beta\",\"build_id\":\"b7\"}");
    expect(started.ok && has(started.data_json, "\"pending\":true,\"id\":1,\"idempotency_key\":\""), "the call returns at once");
    expect(game.sent.size() == 1 && game.sent[0].url == kTokens && game.sent[0].body == "{\"audience\":\"sapi\"}" &&
               game.sent[0].authorization == "Bearer login-1" && game.sent[0].timeout_seconds == 15, "the login only buys a token");
    expect(game.pending(), "pending while the token is on its way");
    game.token("scoped-1");
    expect(game.sent.size() == 2, "then the call goes out");
    const blazium::HttpRequest& request = game.sent[1];
    expect(request.method == "POST" && request.url == kLogic + "submit_score", "game and logic are in the address");
    expect(request.body == "{\"score\":1200}", "the body is the table of the game");
    expect(request.authorization == "Bearer scoped-1", "the call carries the token, never the login");
    expect(request.headers.at("X-Blazium-Channel") == "beta" && request.headers.at("X-Build-Id") == "b7" &&
               request.headers.at("Content-Type") == "application/json", "headers");
    expect(has(started.data_json, request.idempotency_key) && request.idempotency_key.size() == 32, "the game can read the key");
    expect(request.timeout_seconds == 15, "a try takes 15 seconds at most");
    expect(game.pending(), "pending until the answer is there");
    game.reply(answer(200, "{\"best\":true}"));
    const blazium::Result done = game.result();
    expect(done.ok && done.data_json == "{\"pending\":false,\"id\":1,\"status\":200,\"body\":{\"best\":true}}", "the answer of the script");
    expect(game.result().code == "BAD_REQUEST", "an answer is given once");

    game.call("sapi", "call_logic", "{\"logic\":\"best\",\"method\":\"get\",\"query\":{\"name\":\"A & B\",\"top\":3,\"none\":null}}");
    expect(game.sent.size() == 3 && game.sent[2].url == kLogic + "best?name=A%20%26%20B&top=3", "a second call uses the same token, a GET has a query");
    expect(game.sent[2].idempotency_key.empty() && game.sent[2].body.empty(), "a GET has no key and no body");
    game.reply(answer(200, "not json \"at all\""));
    expect(has(game.result(2).data_json, "\"body\":\"not json \\\"at all\\\"\""), "text that is not JSON comes as text");
}

void repeats() {
    const struct {
        int status;
        int original;
        int tries;
    } cases[] = {{503, 0, 4}, {504, 503, 4}, {429, 0, 4}, {0, 0, 4}, {504, 0, 1}, {504, 504, 1}, {500, 0, 1}, {502, 0, 1}, {400, 0, 1}, {409, 0, 1}};
    for (const auto& test : cases) {
        const std::string name = std::to_string(test.status) + "/" + std::to_string(test.original);
        Game game;
        game.call("sapi", "invoke", "{\"logic\":\"daily\",\"idempotency_key\":\"daily-2026-12-27\"}");
        game.token("scoped-1");
        for (int64_t gap : {500, 1000, 2000}) {
            const size_t before = game.sent.size();
            game.reply(answer(test.status, "<html>", test.original));
            if (test.tries == 1) {
                break;
            }
            game.wait(gap - 1);
            expect(game.sent.size() == before && game.pending(), name + " waits before the next try");
            game.wait(1);
            expect(game.sent.size() == before + 1, name + " tries again");
        }
        if (test.tries == 4) {
            game.reply(answer(test.status, "<html>", test.original));
        }
        game.wait(60000);
        expect(static_cast<int>(game.sent.size()) == 1 + test.tries, name + " has the right number of tries");
        for (size_t i = 1; i < game.sent.size(); ++i) {
            expect(game.sent[i].idempotency_key == "daily-2026-12-27", name + " keeps the key");
        }
        const blazium::Result done = game.result();
        expect(!done.ok && done.status == test.status, name + " ends as an error");
        expect(!has(done.message, "<html>"), name + " does not show a page as the reason");
    }

    Game game;
    game.call("sapi", "invoke", "{\"logic\":\"daily\"}");
    game.token("scoped-1");
    game.reply(answer(503, "", 0, 3));
    game.wait(2999);
    expect(game.sent.size() == 2, "Retry-After counts");
    game.wait(1);
    expect(game.sent.size() == 3, "and is kept to");
    game.reply(answer(429, "", 0, 600));
    game.wait(8000);
    expect(game.sent.size() == 4, "but never longer than 8 seconds");
    game.reply(answer(200, "{}"));
    expect(game.result().ok, "a later try can succeed");
}

void errors() {
    Game game;
    game.call("sapi", "invoke", "{\"logic\":\"buy\"}");
    game.token("old");
    game.reply(answer(401, "{}"));
    expect(game.sent.size() == 3 && game.sent[2].url == kTokens, "a 401 asks for a new token");
    game.token("new");
    expect(game.sent.size() == 4 && game.sent[3].authorization == "Bearer new" && game.sent[3].idempotency_key == game.sent[1].idempotency_key, "and tries once with it");
    game.reply(answer(401, "{\"error\":{\"key\":\"unauthorized\",\"message\":\"sign in\"}}"));
    blazium::Result done = game.result();
    expect(game.sent.size() == 4 && done.code == "AUTH_REQUIRED" && done.key == "unauthorized" && done.message == "sign in", "a second 401 is the end");
    expect(has(done.json(), "\"key\":\"unauthorized\",\"status\":401"), "Lua sees key and status");

    game.call("sapi", "invoke", "{\"logic\":\"buy\"}");
    if (game.sent.back().url == kTokens) {
        game.token("again");
    }
    game.reply(answer(422, "{\"error\":{\"key\":\"not_enough_coins\",\"message\":\"You need 5 more\"}}"));
    done = game.result(2);
    expect(done.code == "BAD_REQUEST" && done.key == "not_enough_coins" && !done.retryable, "the reason of the script");

    game.call("sapi", "invoke", "{\"logic\":\"buy\"}");
    game.reply(answer(403, "{\"error\":{\"key\":\"sapi_off\",\"message\":\"off\"}}"));
    expect(game.result(3).code == "FEATURE_OFF", "switched off");

    game.call("sapi", "invoke", "{\"logic\":\"buy\"}");
    blazium::HttpResponse large;
    large.too_large = true;
    const size_t before = game.sent.size();
    game.reply(large);
    game.wait(60000);
    expect(game.sent.size() == before && game.result(4).code == "SERVER_ERROR", "an answer that is too large is not asked for again");

    // Another player signs in while the call waits for its next try.
    game.call("sapi", "invoke", "{\"logic\":\"buy\"}");
    game.reply(answer(503, ""));
    const size_t tries = game.sent.size();
    game.sign_in("login-2");
    game.wait(500);
    expect(game.sent.size() == tries && game.result(5).code == "AUTH_REQUIRED", "a call never goes out for another player");
    game.call("sapi", "invoke", "{\"logic\":\"buy\"}");
    expect(game.sent.back().url == kTokens && game.sent.back().authorization == "Bearer login-2", "the token of the first player is gone");
}

void nothing_sent() {
    Game guest(false);
    const std::string id = ",\"game_uid\":\"" + kGame + "\"}";
    expect(guest.call("sapi", "invoke", "{\"logic\":\"buy\"" + id).code == "AUTH_REQUIRED", "nobody is signed in");
    for (const char* bad : {"{\"logic\":\"../x\"", "{\"logic\":\"\"", "{\"logic\":\"x\",\"method\":\"TRACE\"", "{\"logic\":\"x\",\"body\":[1]",
                            "{\"logic\":\"x\",\"method\":\"DELETE\",\"body\":{\"a\":1}", "{\"logic\":\"x\",\"channel\":\"a\\r\\nb\"",
                            "{\"logic\":\"x\",\"idempotency_key\":\"short\"", "{\"logic\":\"x\",\"body\":{\"a\":oops}"}) {
        expect(guest.call("sapi", "invoke", bad + std::string(",\"anonymous\":true") + id).code == "BAD_REQUEST", std::string("refused: ") + bad);
    }
    const std::string big(64 * 1024, 'x');
    expect(guest.call("sapi", "invoke", "{\"logic\":\"x\",\"anonymous\":true,\"body\":{\"a\":\"" + big + "\"}" + id).key == "body_too_large", "64 KiB at most");
    expect(guest.call("sapi", "invoke", "{\"logic\":\"x\",\"anonymous\":true}").code == "BAD_REQUEST", "the game has to be known");
    expect(guest.sent.empty(), "and nothing was sent");

    for (const char* name : {"send_action", "send_chat", "set_ready", "kick", "start_game", "get_lobby_data"}) {
        expect(guest.call("lobby", name, "{}").code == "not_supported", std::string(name) + " does not say ok for a guest");
    }
    expect(guest.call("games", "start_login", "{\"game_uid\":\"g\"}").code == "not_supported", "no sign-in without the library");
    Game game;
    expect(game.call("lobby", "send_action", "{}").code == "not_supported", "nor for a signed-in player");
    expect(game.call("games", "progress", "{}").code == "not_supported", "other calls say that they need the library");
    expect(game.sent.empty(), "still nothing was sent");
    expect(game.call("games", "logout", "{}").ok && game.sent.size() == 1 && game.sent[0].authorization == "Bearer login-1" &&
               game.sent[0].url == "https://api.blazium.online/api/v1/private/logout", "logout reaches the service");
    expect(game.call("sapi", "invoke", "{\"logic\":\"x\"}").code == "AUTH_REQUIRED", "and ends the sign-in here");

    blazium::Client bare;
    blazium::CallInput in;
    in.table = "sapi";
    in.name = "invoke";
    in.args_json = "{\"logic\":\"x\"}";
    expect(bare.call(in, nullptr).code == "not_supported", "without a sender the call says so");
}

void anonymous_and_many() {
    Game guest(false);
    const std::string open = "{\"logic\":\"hello\",\"anonymous\":true,\"action\":\"greet\",\"body\":{\"action\":\"x\",\"n\":1},\"game_uid\":\"" + kGame + "\"}";
    expect(guest.call("sapi", "invoke", open).ok && guest.sent.size() == 1, "a call for everybody needs no sign-in");
    expect(guest.sent[0].authorization.empty() && guest.sent[0].body == "{\"n\":1,\"action\":\"greet\"}", "no token, and action as in the browser");
    guest.reply(answer(401, "{}"));
    expect(guest.sent.size() == 1 && guest.result().code == "AUTH_REQUIRED", "and asks for none");
    guest.call("sapi", "get_public_config", "{\"game_uid\":\"" + kGame + "\",\"channel\":\"beta\"}");
    expect(guest.sent[1].method == "GET" && guest.sent[1].url == kLogic + "_config?channel=beta" && guest.sent[1].authorization.empty(), "public config");
    guest.reply(answer(200, "{\"values\":{}}"));
    expect(guest.result(2).ok, "public config answer");

    for (int i = 0; i < 32; ++i) {
        expect(guest.call("sapi", "invoke", open).ok, "32 calls at once");
    }
    expect(guest.call("sapi", "invoke", open).code == "BUSY", "but not more");
    guest.waiting[2](answer(200, "{}"));
    guest.client.update(guest.now);
    expect(guest.call("sapi", "invoke", open).ok, "an answer that nobody took makes room");
    expect(guest.result(3).code == "BAD_REQUEST" && guest.pending(4), "the oldest one is gone, the others stay");
    guest.client.close(guest.now);
    guest.waiting[3](answer(200, "{}")); // the engine may still answer at the end
    expect(guest.result(4).code == "BAD_REQUEST", "closing the game ends the calls");
}

// The page answers after a network call, so its answer has to be asked for as well.
struct Page : blazium::Host {
    std::string params;
    std::deque<std::string> answers;
    bool has_blazium() const override { return true; }
    blazium::Result godot_call(const std::string&, const std::string&) override { return {}; }
    blazium::Result post_token(const std::string&, const std::string&) override { return {}; }
    int godot_start(const std::string& method, const std::string& json) override {
        expect(method == "sapi.call", "the page sends it");
        params = json;
        return 5;
    }
    bool godot_result(int id, blazium::Result& out) override {
        if (id != 5 || answers.empty()) {
            return false;
        }
        out = blazium::page_answer(answers.front());
        answers.pop_front();
        return true;
    }
};

void one_token() {
    Game game;
    game.call("sapi", "invoke", "{\"logic\":\"a\"}");
    game.call("sapi", "invoke", "{\"logic\":\"b\"}");
    game.wait(100);
    expect(game.sent.size() == 1, "two calls ask for one token");
    game.token("scoped-1");
    expect(game.sent.size() == 3 && game.sent[1].url == kLogic + "a" && game.sent[2].url == kLogic + "b", "then both go out");

    Game refused;
    refused.call("sapi", "invoke", "{\"logic\":\"a\"}");
    refused.call("sapi", "invoke", "{\"logic\":\"b\"}");
    refused.reply(answer(403, "{}"));
    expect(refused.result(1).code == "AUTH_REQUIRED" && refused.sent.size() == 2 && refused.sent[1].url == kTokens, "the second one asks for itself");
}

void in_the_browser() {
    Page page;
    blazium::Client client;
    blazium::CallInput in;
    in.web = true;
    in.table = "sapi";
    auto call = [&](const char* name, const std::string& args) {
        in.name = name;
        in.args_json = args;
        return client.call(in, &page);
    };
    const blazium::Result started = call("invoke", "{\"logic\":\"best\",\"body\":{\"a\":1}}");
    expect(started.ok && has(started.data_json, "\"pending\":true,\"id\":1"), "the same start in the browser");
    expect(has(page.params, "\"logic\":\"best\",\"body\":{\"a\":1},\"idempotency_key\":\""), "the page gets the arguments and a key");
    expect(has(call("result", "{\"id\":1}").data_json, "\"pending\":true"), "pending in the browser");
    page.answers.push_back("{\"ok\":true,\"data\":{\"best\":7}}");
    expect(call("result", "{\"id\":1}").data_json == "{\"pending\":false,\"id\":1,\"status\":200,\"body\":{\"best\":7}}", "the same answer in the browser");
    call("invoke", "{\"logic\":\"best\"}");
    page.answers.push_back("{\"ok\":false,\"error\":{\"code\":\"BAD_REQUEST\",\"message\":\"no\",\"retryable\":false,\"details\":{\"status\":422,\"key\":\"not_enough_coins\"}}}");
    const blazium::Result failed = call("result", "{\"id\":2}");
    expect(failed.code == "BAD_REQUEST" && failed.key == "not_enough_coins" && failed.status == 422, "the same error in the browser");
}

void other_page_calls() {
    struct Pages : blazium::Host {
        std::vector<std::string> methods;
        std::vector<int> dropped;
        int at_once = 0;
        std::deque<std::pair<int, std::string>> answers;
        bool has_blazium() const override { return true; }
        blazium::Result godot_call(const std::string&, const std::string&) override {
            ++at_once;
            return blazium::page_answer("{\"ok\":true,\"show\":true}");
        }
        blazium::Result post_token(const std::string&, const std::string&) override { return {}; }
        int godot_start(const std::string& method, const std::string&) override {
            methods.push_back(method);
            return 100 + static_cast<int>(methods.size());
        }
        bool godot_result(int id, blazium::Result& out) override {
            for (auto it = answers.begin(); it != answers.end(); ++it) {
                if (it->first == id) {
                    out = blazium::page_answer(it->second);
                    answers.erase(it);
                    return true;
                }
            }
            return false;
        }
        void godot_drop(int id) override { dropped.push_back(id); }
    } page;
    blazium::Client client;
    auto call = [&](const char* table, const char* name, const std::string& args) {
        blazium::CallInput in;
        in.web = true;
        in.table = table;
        in.name = name;
        in.args_json = args;
        return client.call(in, &page);
    };
    expect(call("games", "ownership", "{}").data_json == "{\"pending\":true,\"id\":1}", "ownership is answered later");
    expect(call("lobby", "send_action", "{\"action_id\":\"move\"}").data_json == "{\"pending\":true,\"id\":2}", "so is a lobby action");
    call("games", "progress", "{}");
    page.answers = {{102, "{\"ok\":true,\"data\":{\"request_id\":\"7\",\"lobby\":\"L\"}}"},
                    {101, "{\"ok\":true,\"data\":{\"ok\":true,\"owned\":true,\"id\":\"x\"}}"},
                    {103, "{\"ok\":false,\"error\":{\"code\":\"AUTH_REQUIRED\",\"message\":\"sign in\",\"retryable\":false}}"}};
    expect(call("games", "result", "{\"id\":1}").data_json == "{\"pending\":false,\"id\":1,\"ok\":true,\"owned\":true}", "the fields of the page");
    expect(call("lobby", "result", "{\"id\":2}").data_json == "{\"pending\":false,\"id\":2,\"request_id\":\"7\",\"lobby\":\"L\"}", "answers come in any order");
    expect(call("service", "result", "{\"id\":3}").code == "AUTH_REQUIRED", "the error of the page");
    expect(call("service", "call_service", "{\"method\":\"defoldConsent.poll\",\"params\":{}}").ok && page.at_once == 1, "the consent window is answered at once");

    call("games", "ownership", "{}");
    for (int i = 0; i < 100; ++i) {
        expect(call("games", "track", "{\"name\":\"step\"}").ok, "events always go out");
    }
    expect(page.dropped.size() == 69 && page.methods.size() == 104, "answers to events do not pile up");
    expect(has(call("games", "result", "{\"id\":4}").data_json, "\"pending\":true"), "and do not push out a call that the game waits for");
    for (int i = 0; i < 31; ++i) {
        expect(call("games", "progress", "{}").ok, "32 calls fit");
    }
    expect(call("games", "progress", "{}").code == "BUSY", "one more does not");
    expect(call("games", "track", "{\"name\":\"step\"}").ok, "an event still goes out");
}

void headers() {
    const auto read = [](const std::string& line) {
        blazium::HttpResponse out;
        blazium::read_header(out, line.data(), line.size());
        return out;
    };
    expect(read("x-do-orig-status: 503").original_status == 503 && read("X-Do-Orig-Status:503\r\n").original_status == 503, "original status");
    expect(read("Retry-After: 2").retry_after_seconds == 2 && read("retry-after: 0.4").retry_after_seconds == 1, "waiting time");
    expect(read("Retry-After: Wed, 21 Oct 2026 07:28:00 GMT").retry_after_seconds == 0 && read("Retry-After: -5").retry_after_seconds == 0, "a date is left out");
    expect(read("Content-Length: 503").original_status == 0 && read("junk").original_status == 0, "other headers");
}

// On macOS and iOS nobody checks who the server is. The login and the tokens stay on the device.
void server_not_checked() {
    Game game;
    game.client.set_login_allowed(false);
    const blazium::Result refused = game.call("sapi", "invoke", "{\"logic\":\"score\"}");
    expect(refused.code == "SERVER_NOT_CHECKED" && !refused.retryable && game.sent.empty(), "a call for the player sends nothing");
    expect(game.call("sapi", "invoke", "{\"logic\":\"open\",\"method\":\"GET\",\"anonymous\":true}").ok && game.sent.size() == 1 &&
               game.sent[0].authorization.empty(), "an anonymous call still works, without a token");
    expect(game.call("games", "logout", "{}").ok && game.sent.size() == 1, "logout forgets the login here and sends it nowhere");

    Game open;
    open.client.set_login_allowed(true);
    expect(open.call("sapi", "invoke", "{\"logic\":\"score\"}").ok && open.sent.size() == 1 && open.sent[0].authorization == "Bearer login-1", "the developer turned it on");
    expect(open.call("games", "logout", "{}").ok && open.sent.back().url == "https://api.blazium.online/api/v1/private/logout", "and logout reaches the service");
}

} // namespace

int main() {
    a_signed_in_call();
    repeats();
    errors();
    nothing_sent();
    anonymous_and_many();
    server_not_checked();
    one_token();
    in_the_browser();
    other_page_calls();
    headers();
    if (g_failures != 0) {
        std::cerr << g_failures << " failure(s)\n";
        return EXIT_FAILURE;
    }
    std::cout << "blazium scripted api tests passed\n";
    return EXIT_SUCCESS;
}

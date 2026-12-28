#include "core/blazium_api.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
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

class FakeHost : public blazium::Host {
public:
    bool present = true;
    std::string last_method;
    std::string last_url;
    std::string last_audience;
    bool has_blazium() const override { return present; }
    blazium::Result godot_call(const std::string& method, const std::string&) override {
        last_method = method;
        blazium::Result result;
        result.ok = true;
        result.data_json = std::string("{\"method\":\"") + method + "\"}";
        return result;
    }
    blazium::Result post_token(const std::string& url, const std::string& audience) override {
        last_url = url;
        last_audience = audience;
        blazium::Result result;
        result.ok = true;
        result.data_json = "{\"token\":\"scoped\",\"expires_in\":600,\"audience\":\"" + audience + "\"}";
        return result;
    }
};

} // namespace

int main() {
    expect(blazium::registry_complete(), "every client method is registered");
    expect(blazium::find_spec("data", "global") == nullptr, "server data store is not a client function");
    expect(blazium::find_spec("secrets", "get") == nullptr, "server secrets are not a client function");

    expect(blazium::token_url("https://game.play.blazium.online") ==
               "https://game.play.blazium.online/blazium/token",
           "play origin token url");
    expect(blazium::token_url("https://123456789012345678.discordsays.com") ==
               "https://123456789012345678.discordsays.com/.proxy/blazium/token",
           "discord proxy token url");
    expect(blazium::token_url("http://localhost").empty(), "http origins are refused");
    expect(blazium::allowed_audience("sapi") && blazium::allowed_audience("lobby"), "audiences");
    expect(!blazium::allowed_audience("server") && !blazium::allowed_audience("admin"), "rejected audiences");

    blazium::TokenCache cache;
    cache.put("sapi", "one", 600, 1'000);
    std::string token;
    expect(cache.get("sapi", 1'000, token) && token == "one", "token is cached");
    expect(!cache.get("sapi", 1'000 + 600'000, token), "token expires before the margin");
    cache.forget();
    expect(!cache.get("sapi", 1'000, token), "forget drops tokens");

    int sends = 0;
    blazium::Client client([&](const blazium::HttpRequest& request) {
        ++sends;
        blazium::HttpResponse response;
        expect(!request.idempotency_key.empty(), "sapi retry keeps an idempotency key");
        response.status = sends < 3 ? 503 : 200;
        response.body = "{\"ok\":true}";
        return response;
    });
    blazium::CallInput sapi;
    sapi.table = "sapi";
    sapi.name = "invoke";
    sapi.args_json = "{\"logic\":\"daily\"}";
    const blazium::Result sapi_result = client.call(sapi, nullptr);
    expect(sapi_result.ok, "sapi retries until success");
    expect(sends == 3, "sapi uses three attempts");
    const blazium::SapiAttempt stop = blazium::sapi_attempt(400, 0, 3);
    expect(!stop.retry, "client errors are not retried");
    const int answers[][3] = {{503, 0, 4}, {504, 503, 4}, {504, 0, 1}, {504, 504, 1}, {500, 0, 1}, {502, 0, 1}};
    for (const auto& answer : answers) {
        std::vector<std::string> keys;
        blazium::Client refused([&](const blazium::HttpRequest& request) {
            keys.push_back(request.idempotency_key);
            blazium::HttpResponse response;
            response.status = answer[0];
            response.original_status = answer[1];
            return response;
        });
        expect(!refused.call(sapi, nullptr).ok, "a refused sapi call fails");
        expect(static_cast<int>(keys.size()) == answer[2], "only a 503, also as a replaced 504, is sent again");
        for (const std::string& key : keys) {
            expect(key == keys.front(), "every try has the same key");
        }
    }

    std::string sent;
    blazium::LobbySession session([&](const std::string& frame) { sent = frame; });
    session.admit("ticket-1", "lobby-9");
    const std::string frame = session.send_op("send_action", "{\"action_id\":\"move\"}", 50);
    expect(frame.find("\"v\":1") != std::string::npos, "envelope version");
    expect(frame.find("\"layer\":\"client\"") != std::string::npos, "envelope layer");
    expect(frame.find("\"op\":\"send_action\"") != std::string::npos, "envelope op");
    expect(frame.find("\"lobby\":\"lobby-9\"") != std::string::npos, "envelope lobby");
    expect(sent == frame, "session writes the frame");
    blazium::Envelope decoded;
    expect(blazium::decode_envelope(frame, decoded) && decoded.op == "send_action", "decode op");

    FakeHost host;
    blazium::CallInput web;
    web.web = true;
    web.origin = "https://game.play.blazium.online";
    web.table = "service";
    web.name = "prompt_sign_in";
    expect(client.call(web, &host).ok && host.last_method == "auth.promptSignIn", "prompt sign-in");
    web.name = "game_ready";
    expect(client.call(web, &host).ok && host.last_method == "lifecycle.ready", "lifecycle ready");
    web.table = "sapi";
    web.name = "invoke";
    expect(client.call(web, &host).ok && host.last_method == "sapi.call", "sapi.call");
    web.table = "service";
    web.name = "lobby_token";
    expect(client.call(web, &host).ok && host.last_method == "lobby.token", "lobby.token");
    web.table = "games";
    web.name = "unlock_achievement";
    const blazium::Result achievement = client.call(web, &host);
    expect(achievement.ok && host.last_method == "player.achievement", "achievements go through the host");
    web.name = "sign_in_with_steam_ticket";
    expect(client.call(web, &host).code == "NOT_SUPPORTED", "steam is desktop only");
    web.table = "games";
    web.name = "init_server";
    expect(client.call(web, &host).code == "NOT_SUPPORTED", "dedicated server is desktop only");
    web.table = "games";
    web.name = "request_scoped_token";
    web.args_json = "{\"audience\":\"sapi\"}";
    web.now_ms = 10'000;
    const blazium::Result scoped = client.call(web, &host);
    expect(scoped.ok && host.last_audience == "sapi", "sapi token audience");
    expect(host.last_url == "https://game.play.blazium.online/blazium/token", "token stays on the play origin");
    web.origin = "https://123456789012345678.discordsays.com";
    client.call(web, &host);
    expect(host.last_url.find(".discordsays.com/.proxy/blazium/token") != std::string::npos, "discord token url");
    web.args_json = "{\"audience\":\"admin\"}";
    expect(client.call(web, &host).code == "bad_audience", "admin audience is refused");

    host.present = false;
    web.origin = "https://game.play.blazium.online";
    web.args_json = "{}";
    web.table = "service";
    web.name = "game_ready";
    expect(client.call(web, &host).code == "NO_HOST", "missing host");

    web.name = "call_service";
    web.args_json = "{\"method\":\"ads.show\",\"params\":{}}";
    host.present = true;
    expect(client.call(web, &host).code == "NOT_SUPPORTED", "ads namespace");
    web.args_json = "{\"method\":\"daily.status\",\"params\":{}}";
    expect(client.call(web, &host).ok && host.last_method == "daily.status", "feature namespace");

    std::string seen;
    client.set_listener([&](const std::string& event, const std::string&) { seen = event; });
    for (int i = 0; i < blazium::event_count(); ++i) {
        client.emit(blazium::event_names()[i], "{}");
        expect(seen == blazium::event_names()[i], "listener receives host event");
    }
    client.emit("not-an-event", "{}");
    expect(seen != "not-an-event", "unknown events are ignored");

    blazium::CallInput desktop;
    desktop.table = "lobby";
    desktop.name = "send_action";
    desktop.args_json = "{\"action_id\":\"move\"}";
    desktop.now_ms = 9;
    expect(client.call(desktop, nullptr).ok, "desktop lobby action encodes a frame");

    std::string login_url;
    blazium::Client offline([&](const blazium::HttpRequest& request) {
        login_url = request.url;
        blazium::HttpResponse response;
        response.status = 200;
        response.body = request.method == "POST"
                            ? "{\"cid\":\"c1\",\"secret\":\"s1\",\"login_url\":\"https://login.example/c\",\"user_code\":\"ABCD\"}"
                            : "{\"state\":\"waiting\"}";
        return response;
    });
    blazium::CallInput login;
    login.table = "games";
    login.name = "start_login";
    login.args_json = "{\"game_uid\":\"game-1\"}";
    const blazium::Result started = offline.call(login, nullptr);
    if (!login_url.empty()) {
        expect(started.ok, "missing library starts the https sign-in");
        expect(login_url.find("https://login.blazium.online/api/v1/session") != std::string::npos, "session url");
    }

    if (!login_url.empty()) {
        std::vector<std::string> sockets;
        int http_calls = 0;
        blazium::Client connected([&](const blazium::HttpRequest& request) {
            http_calls += 1;
            blazium::HttpResponse response;
            response.status = 200;
            if (request.url.find("/private/lobbies") != std::string::npos) {
                response.body = "{\"data\":{\"ticket\":\"t1\",\"lobby_id\":\"L1\"}}";
            } else if (request.url.find("/public/token/refresh") != std::string::npos) {
                response.body = "{\"jwt\":\"refreshed-jwt\"}";
            } else if (request.url.find("/steam/") != std::string::npos) {
                response.body = "{\"jwt\":\"steam-jwt\"}";
            } else {
                response.status = 500;
                response.body = request.url;
            }
            return response;
        });
        connected.set_socket([&](const std::string& url, const std::string& protocols, const std::string& outbound, std::string& inbound) {
            sockets.push_back(url + " " + outbound);
            if (url.find("/api/v1/connect") != std::string::npos) {
                expect(protocols.find("blazium,game-1") != std::string::npos, "login socket protocols");
                expect(outbound.find("getid") != std::string::npos, "login socket asks for an id");
                inbound = "{\"action\":\"jwt\",\"jwt\":\"game-jwt\"}";
                return true;
            }
            return url.find("wss://lobby.blazium.online/") != std::string::npos;
        });
        const blazium::Result socket_login = connected.call(login, nullptr);
        expect(socket_login.ok, "a socket signs in without the https poll");
        expect(http_calls == 0, "the https poll waits until the socket is unavailable");
        expect(!sockets.empty() && sockets[0].find("wss://login.blazium.online/api/v1/connect") != std::string::npos, "login socket url");
        blazium::CallInput action = desktop;
        const blazium::Result sent = connected.call(action, nullptr);
        expect(sent.ok && sent.data_json.find("\"socket\":true") != std::string::npos, "lobby action uses the socket after the jwt");
        expect(sent.data_json.find("t1") != std::string::npos, "lobby admit ticket");
        bool saw_lobby = false;
        for (const std::string& line : sockets) {
            if (line.find("wss://lobby.blazium.online/") != std::string::npos && line.find("\"op\":\"auth\"") != std::string::npos) {
                saw_lobby = true;
            }
        }
        expect(saw_lobby, "lobby socket receives the auth envelope");
        blazium::CallInput refresh;
        refresh.table = "games";
        refresh.name = "refresh_session";
        expect(connected.call(refresh, nullptr).ok, "refresh uses the private api");
        blazium::CallInput steam;
        steam.table = "games";
        steam.name = "sign_in_with_steam_ticket";
        steam.args_json = "{\"game_uid\":\"game-1\",\"ticket\":\"abc\"}";
        expect(connected.call(steam, nullptr).data_json.find("steam-jwt") != std::string::npos, "steam ticket uses the private api");
    }

    if (g_failures != 0) {
        std::cerr << g_failures << " failure(s)\n";
        return EXIT_FAILURE;
    }

    // Analytics persistence, real queue, consent & single-player-across-restarts (#768)
    {
        const auto dir = std::filesystem::temp_directory_path() / ("blazium_defold_core_" + blazium::new_random_hex32());
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);

        std::vector<blazium::HttpRequest> sent1;
        blazium::Client run1([&](const blazium::HttpRequest& req) {
            sent1.push_back(req);
            blazium::HttpResponse resp;
            resp.status = 202;
            resp.body = "{\"count\":1,\"rejected\":[]}";
            return resp;
        });
        run1.set_storage_dir(dir.string());

        blazium::CallInput cfg;
        cfg.table = "games";
        cfg.name = "configure_analytics";
        cfg.args_json = "{\"app_id\":\"11111111-1111-4111-8111-111111111111\",\"build_id\":\"bld-defold-1\",\"require_consent\":true,\"app_version\":\"1.4.0\"}";
        cfg.now_ms = 1700000000000LL;
        expect(run1.call(cfg, nullptr).ok, "configure analytics succeeds");

        // Before consent: no install_id saved, no events stored or sent.
        blazium::CallInput uid_call;
        uid_call.table = "games";
        uid_call.name = "device_uid";
        uid_call.now_ms = 1700000000000LL;
        const auto before_uid = run1.call(uid_call, nullptr);
        expect(before_uid.data_json.find("\"install_id\":\"\"") != std::string::npos,
               "no install_id before consent");

        blazium::CallInput pre_ev;
        pre_ev.table = "games";
        pre_ev.name = "level_start";
        pre_ev.args_json = "{\"level\":\"1-1\"}";
        pre_ev.now_ms = 1700000001000LL;
        const auto pre_res = run1.call(pre_ev, nullptr);
        expect(pre_res.data_json.find("\"queued\":false") != std::string::npos,
               "events are not queued before consent when require_consent=true");

        // Grant consent -> creates & persists random 32-hex install_id.
        blazium::CallInput consent;
        consent.table = "games";
        consent.name = "set_consent";
        consent.args_json = "{\"analytics\":true}";
        consent.now_ms = 1700000002000LL;
        const auto c_res = run1.call(consent, nullptr);
        expect(c_res.ok && c_res.data_json.find("\"consent\":\"granted\"") != std::string::npos, "consent granted");
        const auto id_pos = c_res.data_json.find("\"install_id\":\"");
        expect(id_pos != std::string::npos, "install_id returned after consent");
        const std::string install_id_run1 = id_pos != std::string::npos ? c_res.data_json.substr(id_pos + 14, 32) : "";
        expect(install_id_run1.size() == 32, "install_id is 32 hex chars");

        // Queue events on run 1 WITHOUT flushing -> must persist to disk and NOT send immediately.
        blazium::CallInput q;
        q.table = "games";
        q.name = "queue_event";
        q.args_json = "{\"event\":\"level_complete\",\"level\":\"1-1\",\"score\":900}";
        q.now_ms = 1700000003000LL;
        expect(run1.call(q, nullptr).data_json.find("\"queued\":true") != std::string::npos,
               "queue_event queues persistently");
        blazium::CallInput pur;
        pur.table = "games";
        pur.name = "purchase";
        pur.args_json = "{\"currency\":\"USD\",\"amount\":499,\"item_id\":\"starter\"}";
        pur.now_ms = 1700000004000LL;
        expect(run1.call(pur, nullptr).data_json.find("\"queued\":true") != std::string::npos,
               "typed purchase queues");
        expect(sent1.empty(), "queue_event does not send immediately before flush");

        // Start a brand-new Defold game process (run 2) with the same storage_dir.
        std::vector<blazium::HttpRequest> sent2;
        int attempt_num = 0;
        blazium::Client run2([&](const blazium::HttpRequest& req) {
            ++attempt_num;
            sent2.push_back(req);
            blazium::HttpResponse resp;
            if (attempt_num == 1) {
                resp.status = 429;
                resp.retry_after_seconds = 5;
                resp.body = "{\"error\":\"rate limited\"}";
                return resp;
            }
            resp.status = 202;
            resp.body = "{\"count\":3,\"rejected\":[]}";
            return resp;
        });
        run2.set_storage_dir(dir.string());
        expect(run2.call(cfg, nullptr).ok, "run2 configures cleanly");

        const auto uid2 = run2.call(uid_call, nullptr);
        expect(uid2.data_json.find(install_id_run1) != std::string::npos,
               "two starts of a Defold game share the exact same saved install_id (one player)");

        // Enqueue a new event on run 2, then flush: first attempt gets 429 -> keeps events!
        blazium::CallInput run2_ev;
        run2_ev.table = "games";
        run2_ev.name = "currency_earned";
        run2_ev.args_json = "{\"currency\":\"gold\",\"amount\":50}";
        run2_ev.now_ms = 1700000010000LL;
        expect(run2.call(run2_ev, nullptr).data_json.find("\"queue_size\":3") != std::string::npos,
               "run2 restored 2 events from disk + added 1 = 3 queued");

        blazium::CallInput fl;
        fl.table = "games";
        fl.name = "flush_events";
        fl.now_ms = 1700000011000LL;
        const auto r429 = run2.call(fl, nullptr);
        expect(!r429.ok && r429.code == "RATE_LIMITED", "429 returns RATE_LIMITED and keeps queue");

        fl.now_ms = 1700000020000LL;
        const auto r202 = run2.call(fl, nullptr);
        expect(r202.ok && r202.data_json.find("\"sent\":3") != std::string::npos,
               "retry delivers all 3 events across restarts");
        expect(sent2.size() == 2, "429 retried cleanly");
        if (sent2.size() >= 2) {
            expect(sent2[1].body.find(install_id_run1) != std::string::npos,
                   "flushed batch carries the single persistent install_id");
            expect(sent2[1].body.find("\"anonymous\":false") != std::string::npos,
                   "consented events send anonymous=false");
            expect(sent2[1].body.find("\"partial\":true") != std::string::npos,
                   "batch sends partial=true");
            expect(sent2[0].body.find("\"sent_at\":1700000011,") != std::string::npos &&
                       sent2[1].body.find("\"sent_at\":1700000020,") != std::string::npos,
                   "each attempt says when it is sent");
        }

        // Queue cap drops free events before purchase.
        blazium::CallInput cap_cfg = cfg;
        cap_cfg.args_json = "{\"max_queue_events\":2}";
        run2.call(cap_cfg, nullptr);
        run2.call(pur, nullptr);
        blazium::CallInput free1;
        free1.table = "games";
        free1.name = "track";
        free1.args_json = "{\"name\":\"free_one\"}";
        free1.now_ms = 1700000021000LL;
        run2.call(free1, nullptr);
        free1.args_json = "{\"name\":\"free_two\"}";
        free1.now_ms = 1700000022000LL;
        run2.call(free1, nullptr);
        sent2.clear();
        run2.call(fl, nullptr);
        expect(!sent2.empty() && sent2[0].body.find("\"purchase\"") != std::string::npos &&
                   sent2[0].body.find("\"free_one\"") == std::string::npos,
               "queue cap drops free events before purchases");

        // Declining consent empties queue and removes saved install_id.
        run2.call(pur, nullptr);
        consent.args_json = "{\"analytics\":false}";
        const auto denied = run2.call(consent, nullptr);
        expect(denied.ok && denied.data_json.find("\"queued\":0") != std::string::npos,
               "set_consent(false) empties queue and deletes install_id");
        expect(run2.call(uid_call, nullptr).data_json.find("\"install_id\":\"\"") != std::string::npos,
               "device_uid empty after consent denied");

        // Web routing forwards typed analytics calls to window.Blazium.
        FakeHost web_host;
        blazium::CallInput web_ev;
        web_ev.web = true;
        web_ev.table = "games";
        web_ev.name = "level_complete";
        web_ev.args_json = "{\"level\":\"w1\"}";
        expect(run2.call(web_ev, &web_host).ok && web_host.last_method == "analytics.levelComplete",
               "HTML5 level_complete forwards to analytics.levelComplete");
        web_ev.name = "queue_event";
        expect(run2.call(web_ev, &web_host).ok && web_host.last_method == "analytics.track",
               "HTML5 queue_event forwards to analytics.track");
        web_ev.name = "flush_events";
        expect(run2.call(web_ev, &web_host).ok && web_host.last_method == "analytics.flush",
               "HTML5 flush_events forwards to analytics.flush");

        std::filesystem::remove_all(dir, ec);
    }

    // Bug reports.
    {
        const std::string app = "11111111-1111-4111-8111-111111111111";
        const auto shot = std::filesystem::temp_directory_path() / ("blazium_shot_" + blazium::new_random_hex32() + ".png");
        const std::string png = std::string("\x89PNG\r\n\x1a\n", 8) + std::string("a\0b", 3);
        std::ofstream(shot, std::ios::binary) << png;
        const std::string path = shot.generic_u8string();
        std::vector<blazium::HttpRequest> sent;
        blazium::HttpResponse reply;
        reply.status = 201;
        reply.body = "{\"data\":{\"bug_uid\":\"bug_1\",\"status\":\"open\"}}";
        auto games = [](const std::string& name, const std::string& args) {
            blazium::CallInput input;
            input.table = "games";
            input.name = name;
            input.args_json = args;
            return input;
        };
        auto has = [](const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; };

        blazium::Client bugs([&](const blazium::HttpRequest& request) {
            sent.push_back(request);
            return reply;
        });
        const auto own_dir = std::filesystem::temp_directory_path() / ("blazium_bug_" + blazium::new_random_hex32());
        bugs.set_storage_dir(own_dir.string()); // no answer of another test
        expect(has(bugs.call(games("bug_report_result", "{}"), nullptr).data_json, "\"state\":\"none\""), "no report yet");
        blazium::Result result = bugs.call(games("report_bug", "{\"message\":\"stuck\"}"), nullptr);
        expect(!result.ok && result.code == "BAD_REQUEST" && sent.empty(), "a report needs the app id and build id");
        bugs.call(games("configure_analytics", "{\"app_id\":\"" + app + "\",\"build_id\":\"build-7\",\"app_version\":\"1.2\"}"), nullptr);
        expect(!bugs.call(games("report_bug", "{\"message\":\" \"}"), nullptr).ok, "a report needs a message");

        // Nobody is signed in.
        result = bugs.call(games("report_bug", "{\"message\":\"line one\\nline two\",\"log\":\"the log\",\"screenshot_path\":\"" + path + "\"}"), nullptr);
        expect(result.ok && has(result.data_json, "\"bug_uid\":\"bug_1\"") && has(result.data_json, "\"screenshot_missing\":\"\""), "the report is stored");
        expect(sent.size() == 1, "one request");
        blazium::HttpRequest& first = sent.back();
        expect(first.url == "https://api.blazium.online/api/v1/public/bugs" && first.authorization.empty(), "guest route");
        expect(first.headers["X-App-Id"] == app && first.headers["X-Build-Id"] == "build-7", "app and build headers");
        const std::string kind = first.headers["Content-Type"];
        expect(has(kind, "multipart/form-data; boundary="), "a form");
        const std::string boundary = kind.substr(kind.find('=') + 1);
        expect(first.body.compare(0, boundary.size() + 4, "--" + boundary + "\r\n") == 0, "the form starts with its boundary");
        expect(has(first.body, "\r\n--" + boundary + "--\r\n"), "the form ends");
        expect(has(first.body, "name=\"message\"\r\n\r\nline one\nline two\r\n"), "the message keeps its lines");
        expect(has(first.body, "name=\"log\"\r\n\r\nthe log\r\n") && has(first.body, "name=\"client_version\"\r\n\r\n1.2\r\n"), "log and version");
        expect(has(first.body, "Content-Type: image/png\r\n\r\n" + png + "\r\n"), "the picture is sent as it is");
        expect(first.idempotency_key.size() == 32, "a retry can be recognised");

        // A picture that cannot be sent does not stop the report.
        result = bugs.call(games("report_bug", "{\"message\":\"m\",\"screenshot_path\":\"/no/such.png\"}"), nullptr);
        expect(result.ok && has(result.data_json, "\"screenshot_missing\":\"the file could not be read\""), "the game is told about the picture");
        expect(!has(sent.back().body, "screenshot"), "no empty picture");

        // The same report again.
        reply.status = 503;
        reply.body = "{\"error\":{\"code\":5030,\"message\":\"try later\"}}";
        result = bugs.call(games("report_bug", "{\"message\":\"m\",\"report_id\":\"0123456789abcdef\"}"), nullptr);
        expect(!result.ok && result.retryable && result.code == "http_503" && result.message == "try later", "the refusal is passed on");
        expect(sent.back().idempotency_key == "0123456789abcdef", "the game may retry with its own id");
        expect(has(bugs.call(games("bug_report_result", "{}"), nullptr).data_json, "\"report_id\":\"0123456789abcdef\""), "the id is there for a retry");
        reply.status = 0;
        result = bugs.call(games("report_bug", "{\"message\":\"m\"}"), nullptr);
        expect(!result.ok && result.code == "NETWORK" && result.retryable, "no network");

        // A player who is signed in.
        reply.status = 200;
        reply.body = "{\"data\":{\"bug_uid\":\"bug_2\"}}";
        bugs.call(games("restore_session", "{\"token\":\"player-jwt\",\"game_uid\":\"" + app + "\"}"), nullptr);
        result = bugs.call(games("report_bug", "{\"message\":\"m\"}"), nullptr);
        expect(result.ok && has(result.data_json, "bug_2"), "stored for the player");
        expect(sent.back().url == "https://api.blazium.online/api/v1/games/" + app + "/bugs" && sent.back().authorization == "Bearer player-jwt", "player route");

        // The play session goes along only while it runs and after a yes to usage events.
        auto session = [&](const char* step) {
            sent.clear();
            expect(bugs.call(games("report_bug", "{\"message\":\"m\"}"), nullptr).ok && !sent.empty(), step);
            const std::string body = sent.empty() ? "" : sent.back().body;
            const std::string head = "name=\"session_id\"\r\n\r\n";
            const size_t at = body.find(head);
            return at == std::string::npos ? std::string() : body.substr(at + head.size(), 32);
        };
        const std::string run = "0123456789abcdef0123456789abcdef";
        bugs.call(games("start_session", "{\"session_id\":\"" + run + "\"}"), nullptr);
        expect(session("a session without an answer").empty(), "no session before the player answered");
        bugs.call(games("set_consent", "{\"analytics\":false}"), nullptr);
        expect(session("a session after a no").empty(), "no session after a no");
        bugs.call(games("set_consent", "{\"analytics\":true}"), nullptr);
        bugs.call(games("start_session", "{\"session_id\":\"" + run + "\"}"), nullptr);
        expect(session("a session after a yes") == run, "the running session after a yes");
        bugs.call(games("end_session", "{}"), nullptr);
        expect(session("an ended session").empty(), "no session after its end");

        // With the engine's network threads the answer comes later.
        std::function<void(const blazium::HttpResponse&)> finish;
        bugs.set_http([&](const blazium::HttpRequest&, std::function<void(const blazium::HttpResponse&)> done) {
            finish = std::move(done);
            return true;
        });
        result = bugs.call(games("report_bug", "{\"message\":\"m\"}"), nullptr);
        expect(result.ok && has(result.data_json, "\"pending\":true"), "the call returns at once");
        expect(bugs.call(games("report_bug", "{\"message\":\"m\"}"), nullptr).code == "BUSY", "one report at a time");
        finish(reply);
        expect(has(bugs.call(games("bug_report_result", "{}"), nullptr).data_json, "\"bug_uid\":\"bug_2\""), "the answer can be read");
        bugs.set_http([](const blazium::HttpRequest&, std::function<void(const blazium::HttpResponse&)>) { return false; });
        expect(bugs.call(games("report_bug", "{\"message\":\"m\"}"), nullptr).code == "NETWORK", "a request that cannot start");

        // In the browser.
        class LaterHost : public FakeHost {
        public:
            std::string params;
            std::string answer;
            int godot_start(const std::string& method, const std::string& params_json) override {
                last_method = method;
                params = params_json;
                return 5;
            }
            bool godot_result(int id, blazium::Result& out) override {
                if (id != 5 || answer.empty()) {
                    return false;
                }
                out = blazium::page_answer(answer);
                return true;
            }
        } page;
        blazium::CallInput web = games("report_bug", "{\"message\":\"say \\\"hi\\\"\",\"report_id\":\"0123456789abcdef\",\"build_id\":\"b-1\",\"screenshot_path\":\"" + path + "\"}");
        web.web = true;
        blazium::CallInput ask = games("bug_report_result", "{}");
        ask.web = true;
        blazium::Client browser;
        result = browser.call(web, &page);
        expect(result.ok && has(result.data_json, "\"pending\":true") && page.last_method == "bugs.report", "the page is asked");
        expect(has(page.params, "\"message\":\"say \\\"hi\\\"\"") && has(page.params, "\"screenshot\":\"data:image/png;base64,iVBORw0KGgphAGI=\""), "message and picture for the page");
        expect(has(page.params, "\"report_id\":\"0123456789abcdef\"") && has(page.params, "\"build_id\":\"b-1\""), "the page gets the report id and the build");
        expect(has(browser.call(ask, &page).data_json, "\"state\":\"sending\""), "the page has not answered");
        page.answer = "{\"ok\":true,\"data\":{\"ok\":true,\"bug_uid\":\"bug_3\"}}";
        expect(has(browser.call(ask, &page).data_json, "\"bug_uid\":\"bug_3\""), "the real answer, not a timeout");
        browser.call(web, &page);
        page.answer = "{\"ok\":false,\"error\":{\"code\":\"FEATURE_OFF\",\"message\":\"off\",\"retryable\":false}}";
        expect(has(browser.call(ask, &page).data_json, "\"code\":\"FEATURE_OFF\""), "the page's own reason");
        page.present = false;
        expect(browser.call(web, &page).code == "NO_HOST", "no page");
        std::error_code ignored;
        std::filesystem::remove(shot, ignored);
        std::filesystem::remove_all(own_dir, ignored);
    }

    if (g_failures != 0) {
        std::cerr << g_failures << " failure(s)\n";
        return EXIT_FAILURE;
    }
    std::cout << "blazium core tests passed\n";
    return EXIT_SUCCESS;
}

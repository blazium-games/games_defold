#include "core/blazium_api.hpp"
#include "core/blazium_jpeg.hpp"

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
    int godot_start(const std::string& method, const std::string&) override {
        last_method = method;
        return 1;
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

    blazium::Client client; // test_sapi.cpp has the tests for the Scripted API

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
    web.args_json = "{\"logic\":\"daily\"}";
    expect(client.call(web, &host).ok && host.last_method == "sapi.call", "sapi.call");
    web.args_json = "{}";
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
    {
        // On desktop and phones the service puts the token into "data".
        std::string url;
        blazium::Client game([&](const blazium::HttpRequest& request) {
            url = request.url;
            blazium::HttpResponse answer;
            answer.status = 200;
            answer.body = "{\"success\":true,\"data\":{\"audience\":\"lobby\",\"expires_in\":600,\"ok\":true,\"token\":\"scoped\"}}";
            return answer;
        });
        blazium::CallInput input;
        input.table = "games";
        input.name = "restore_session";
        input.args_json = "{\"token\":\"login\",\"game_uid\":\"11111111-1111-4111-8111-111111111111\"}";
        game.call(input, nullptr);
        input.name = "request_scoped_token";
        input.args_json = "{\"audience\":\"lobby\"}";
        const blazium::Result token = game.call(input, nullptr);
        expect(token.ok && url == "https://api.blazium.online/api/v1/private/games/11111111-1111-4111-8111-111111111111/tokens", "the scoped token comes from the service");
        const std::string answer = "{\"audience\":\"lobby\",\"expires_in\":600,\"ok\":true,\"token\":\"scoped\"}";
        expect(token.data_json == "{\"data\":" + answer + "," + answer.substr(1), "result.data.token holds the token as in a browser, and result.data.data.token still does");
    }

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
    expect(client.call(desktop, nullptr).code == "not_supported", "a lobby action without a connection does not say ok");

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

        // Web routing forwards typed analytics and launch calls to window.Blazium analytics.* (works signed-out without 403).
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
        web_ev.name = "record_event";
        web_ev.args_json = "{\"name\":\"funnel_step_1\"}";
        expect(run2.call(web_ev, &web_host).ok && web_host.last_method == "analytics.track",
               "HTML5 record_event forwards to analytics.track");
        web_ev.name = "record_standard_events";
        web_ev.args_json = "{\"build_id\":\"b-web\"}";
        expect(run2.call(web_ev, &web_host).ok && web_host.last_method == "analytics.startSession",
               "HTML5 record_standard_events defaults to analytics.startSession (no 403 player.events)");
        web_ev.name = "boot_ok";
        web_ev.args_json = "{\"ms\":320}";
        expect(run2.call(web_ev, &web_host).ok && web_host.last_method == "analytics.track",
               "HTML5 boot_ok forwards to analytics.track");
        web_ev.name = "first_input";
        web_ev.args_json = "{\"ms\":950}";
        expect(run2.call(web_ev, &web_host).ok && web_host.last_method == "analytics.track",
               "HTML5 first_input forwards to analytics.track");
        web_ev.name = "quit";
        web_ev.args_json = "{}";
        expect(run2.call(web_ev, &web_host).ok && web_host.last_method == "analytics.track",
               "HTML5 quit forwards to analytics.track");
        web_ev.name = "record_standard_batch";
        web_ev.args_json = "{\"events\":[\"session_start\",{\"event\":\"boot_ok\",\"ms\":210},{\"event\":\"session_end\",\"seconds\":12},\"quit\"]}";
        expect(run2.call(web_ev, &web_host).ok && web_host.last_method == "analytics.track",
               "HTML5 record_standard_batch routes launch milestones via analytics.*");
        web_ev.name = "flush_events";
        expect(run2.call(web_ev, &web_host).ok && web_host.last_method == "analytics.flush",
               "HTML5 flush_events forwards to analytics.flush");

        // Native standard launch lifecycle (boot_ok, first_input, session_end with seconds, quit) +
        // two distinct players without caller IDs must never collapse into one device ("sdk"/"launcher").
        const auto dir_a = std::filesystem::temp_directory_path() / ("blazium_defold_dev_a_" + blazium::new_random_hex32());
        const auto dir_b = std::filesystem::temp_directory_path() / ("blazium_defold_dev_b_" + blazium::new_random_hex32());
        std::filesystem::remove_all(dir_a, ec);
        std::filesystem::remove_all(dir_b, ec);
        std::vector<blazium::HttpRequest> launch_a;
        std::vector<blazium::HttpRequest> launch_b;
        auto ok202 = [](const blazium::HttpRequest&, std::vector<blazium::HttpRequest>& sink) {
            return [&](const blazium::HttpRequest& req) {
                sink.push_back(req);
                blazium::HttpResponse r;
                r.status = 202;
                r.body = "{\"ok\":true,\"count\":6,\"inserted\":6,\"rejected\":[]}";
                return r;
            };
        };
        blazium::Client player_a(ok202({}, launch_a));
        blazium::Client player_b(ok202({}, launch_b));
        blazium::CallInput setup;
        setup.table = "games";
        setup.name = "configure_analytics";
        setup.args_json = "{\"storage_dir\":\"" + dir_a.string() + "\",\"app_id\":\"11111111-1111-4111-8111-111111111111\",\"build_id\":\"defold-v1\"}";
        setup.now_ms = 1798070400000LL;
        player_a.call(setup, nullptr);
        setup.args_json = "{\"storage_dir\":\"" + dir_b.string() + "\",\"app_id\":\"11111111-1111-4111-8111-111111111111\",\"build_id\":\"defold-v1\"}";
        player_b.call(setup, nullptr);

        blazium::CallInput grant;
        grant.table = "games";
        grant.name = "set_consent";
        grant.args_json = "{\"analytics\":true}";
        grant.now_ms = 1798070401000LL;
        player_a.call(grant, nullptr);
        player_b.call(grant, nullptr);

        blazium::CallInput launch_call;
        launch_call.table = "games";
        launch_call.name = "record_standard_events";
        launch_call.args_json = "{\"build_id\":\"defold-v1\",\"device_uid\":\"sdk\"}";
        launch_call.now_ms = 1798070402000LL;
        expect(player_a.call(launch_call, nullptr).ok, "record_standard_events queues session_start on disk");
        expect(player_b.call(launch_call, nullptr).ok, "player B record_standard_events queues session_start");

        launch_call.name = "boot_ok";
        launch_call.args_json = "{\"ms\":410}";
        launch_call.now_ms = 1798070403000LL;
        expect(player_a.call(launch_call, nullptr).ok, "boot_ok queues with ms");

        launch_call.name = "first_input";
        launch_call.args_json = "{\"ms\":1250}";
        launch_call.now_ms = 1798070404000LL;
        expect(player_a.call(launch_call, nullptr).ok, "first_input queues with ms");

        launch_call.name = "record_event";
        launch_call.args_json = "{\"name\":\"funnel_onboarding_done\",\"fields\":{\"step\":1}}";
        launch_call.now_ms = 1798070405000LL;
        expect(player_a.call(launch_call, nullptr).ok, "funnel event via record_event queues on same public route");

        launch_call.name = "end_session";
        launch_call.args_json = "{\"seconds\":37,\"reason\":\"quit\"}";
        launch_call.now_ms = 1798070439000LL;
        expect(player_a.call(launch_call, nullptr).ok, "end_session with reason=quit queues session_end + quit");

        blazium::CallInput flush_call;
        flush_call.table = "games";
        flush_call.name = "flush_events";
        flush_call.now_ms = 1798070440000LL;
        expect(player_a.call(flush_call, nullptr).ok && launch_a.size() == 1, "player A flushes launch+funnel batch to /public/events");
        expect(player_b.call(flush_call, nullptr).ok && launch_b.size() == 1, "player B flushes launch batch to /public/events");

        if (!launch_a.empty() && !launch_b.empty()) {
            const std::string& ba = launch_a[0].body;
            const std::string& bb = launch_b[0].body;
            expect(launch_a[0].url == "https://api.blazium.online/api/v1/public/events", "launch batch hits /public/events");
            expect(ba.find("\"partial\":true") != std::string::npos, "launch batch sends partial=true");
            expect(ba.find("\"session_start\"") != std::string::npos, "launch batch includes session_start");
            expect(ba.find("\"boot_ok\"") != std::string::npos && ba.find("\"ms\":410") != std::string::npos, "launch batch includes boot_ok with ms");
            expect(ba.find("\"first_input\"") != std::string::npos && ba.find("\"ms\":1250") != std::string::npos, "launch batch includes first_input with ms");
            expect(ba.find("\"funnel_onboarding_done\"") != std::string::npos, "launch batch includes funnel event on same queue");
            expect(ba.find("\"session_end\"") != std::string::npos && ba.find("\"seconds\":37") != std::string::npos, "launch batch includes session_end with seconds");
            expect(ba.find("\"quit\"") != std::string::npos, "launch batch includes quit");
            expect(ba.find("\"install_id\":\"sdk\"") == std::string::npos && ba.find("\"install_id\":\"launcher\"") == std::string::npos, "no placeholder sdk/launcher device ID");
            const std::string id_a = player_a.call(uid_call, nullptr).data_json;
            const std::string id_b = player_b.call(uid_call, nullptr).data_json;
            expect(id_a != id_b && !id_a.empty() && !id_b.empty(), "two SDK players without an ID get two distinct install IDs");
            expect(ba.find("\"install_id\":") != std::string::npos && bb.find("\"install_id\":") != std::string::npos, "both players send real install IDs");
        }

        std::filesystem::remove_all(dir_a, ec);
        std::filesystem::remove_all(dir_b, ec);
        std::filesystem::remove_all(dir, ec);
    }

    // A project with reports off gets one request, then nothing until the next start.
    for (const bool threaded : {true, false}) {
        const auto dir = std::filesystem::temp_directory_path() / ("blazium_defold_off_" + blazium::new_random_hex32());
        std::error_code ec;
        size_t requests = 0;
        std::vector<std::string> lines;
        blazium::HttpResponse off;
        off.status = 403;
        off.body = "{\"success\":false,\"error\":{\"code\":4033,\"message\":\"Reporting is off for this project.\"}}";
        const int64_t start = 1798070400000LL;
        const std::string setup = "{\"storage_dir\":\"" + dir.generic_string() +
                                  "\",\"app_id\":\"11111111-1111-4111-8111-111111111111\",\"build_id\":\"b1\"}";
        const blazium::HttpSend send = [&](const blazium::HttpRequest&) {
            ++requests;
            return off;
        };
        auto begin = [&](blazium::Client& game) {
            if (threaded) {
                game.set_http([&](const blazium::HttpRequest&, std::function<void(const blazium::HttpResponse&)> done) {
                    ++requests;
                    done(off);
                    return true;
                });
            }
            game.set_log([&](bool, const std::string& line) { lines.push_back(line); });
        };
        auto run = [&](blazium::Client& game, const std::string& name, const std::string& args, int64_t now) {
            blazium::CallInput input;
            input.table = "games";
            input.name = name;
            input.args_json = args;
            input.now_ms = now;
            return game.call(input, nullptr);
        };
        auto has = [](const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; };
        blazium::Client game(send);
        begin(game);
        run(game, "configure_analytics", setup, start);
        run(game, "set_consent", "{\"analytics\":true}", start);
        run(game, "track", "{\"name\":\"one\"}", start);
        const auto first = run(game, "flush", "{}", start);
        expect(threaded ? first.ok : !first.ok && first.code == "FEATURE_OFF" && !first.retryable, "a flush without a thread names the reason");
        game.update(start + 1000);
        const auto late = run(game, "track", "{\"name\":\"two\"}", start + 2000);
        expect(late.ok && has(late.data_json, "\"queued\":false") && has(late.data_json, "reporting_off"), "no event is kept while reports are off");
        const auto batch = run(game, "record_standard_batch", "{\"build_id\":\"b1\",\"events\":[{\"event\":\"quit\"}]}", start + 2000);
        expect(batch.ok && has(batch.data_json, "\"queued\":0"), "a batch does not say that it was kept");
        for (int minute = 1; minute < 10; ++minute) {
            game.update(start + minute * 60000);
        }
        run(game, "flush", "{}", start + 700000);
        expect(requests == 1, "a game with reports off is not asked again");
        expect(has(run(game, "analytics_state", "{}", start + 700000).data_json, "\"queued\":0"), "the queue is empty");
        expect(lines.size() == 1 && has(lines[0], "Reporting is off for this project."), "the log says it once");

        blazium::Client next(send);
        begin(next);
        run(next, "configure_analytics", setup, start + 800000);
        expect(has(run(next, "analytics_state", "{}", start + 800000).data_json, "\"queued\":0"), "nothing waits on the disk");
        run(next, "track", "{\"name\":\"three\"}", start + 800000);
        run(next, "flush", "{}", start + 800000);
        expect(requests == 2, "the next start tries once more");
        std::filesystem::remove_all(dir, ec);
    }

    // The engine sends on its own thread, and a debug engine sends each event at once as a test.
    {
        const auto dir = std::filesystem::temp_directory_path() / ("blazium_defold_async_" + blazium::new_random_hex32());
        std::error_code ec;
        std::vector<blazium::HttpRequest> sent;
        std::vector<std::function<void(const blazium::HttpResponse&)>> waiting;
        std::vector<std::string> lines;
        blazium::Client game;
        game.set_http([&](const blazium::HttpRequest& request, std::function<void(const blazium::HttpResponse&)> done) {
            sent.push_back(request);
            waiting.push_back(std::move(done));
            return true;
        });
        game.set_log([&](bool warning, const std::string& line) { lines.push_back((warning ? "W " : "I ") + line); });
        const int64_t start = 1798070400000LL;
        auto run = [&](const std::string& name, const std::string& args, int64_t now) {
            blazium::CallInput input;
            input.table = "games";
            input.name = name;
            input.args_json = args;
            input.now_ms = now;
            return game.call(input, nullptr);
        };
        auto has = [](const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; };
        auto answer = [&](size_t i, int status, const std::string& body) {
            blazium::HttpResponse r;
            r.status = status;
            r.body = body;
            waiting[i](r);
        };
        const std::string setup = "{\"storage_dir\":\"" + dir.generic_string() +
                                  "\",\"app_id\":\"11111111-1111-4111-8111-111111111111\",\"build_id\":\"b1\"}";
        run("configure_analytics", setup, start);
        run("track", "{\"name\":\"too_early\"}", start);
        game.update(start + 100000);
        expect(sent.empty(), "nothing is sent before consent");
        run("set_consent", "{\"analytics\":true}", start);

        run("track", "{\"name\":\"one\"}", start);
        game.update(start + 120000);
        expect(sent.size() == 1 && !has(sent[0].body, "editor_test"), "a player's events go out by themselves and are no tests");
        run("track", "{\"name\":\"two\"}", start + 121000);
        game.update(start + 300000);
        expect(sent.size() == 1, "only one request at a time");
        answer(0, 0, "");
        game.update(start + 300000);
        expect(sent.size() == 1, "a failure waits before the next try");
        game.update(start + 361000);
        expect(sent.size() == 2 && has(sent[1].body, "\"one\"") && has(sent[1].body, "\"two\""), "events of a failed request are sent again");
        run("track", "{\"name\":\"three\"}", start + 362000);
        answer(1, 202, "{\"ok\":true,\"count\":2,\"rejected\":[]}");
        game.update(start + 363000);
        expect(has(run("analytics_state", "{}", start + 363000).data_json, "\"queued\":1"), "only the answered events leave the queue");
        expect(lines.empty(), "a player's game logs no answers");
        const auto flushed = run("flush", "{}", start + 364000);
        expect(flushed.ok && has(flushed.data_json, "\"sending\":1") && sent.size() == 3, "flush sends at once and does not wait");
        answer(2, 202, "{\"ok\":true,\"count\":1,\"rejected\":[]}");
        game.update(start + 364500);

        game.set_debug_engine(true);
        run("level_complete", "{\"level\":\"1\"}", start + 365000);
        expect(sent.size() == 4 && has(sent[3].body, "\"editor_test\":true"), "a debug engine sends at once, as a test");
        run("track", "{\"name\":\"boss_killed\"}", start + 365000);
        answer(3, 202, "{\"ok\":true,\"rejected\":[],\"results\":[{\"index\":0,\"event\":\"level_complete\",\"ok\":true,\"warnings\":"
                       "[{\"field\":\"scroe\",\"message\":\"level_complete has no field scroe. Did you mean score?\"}]}]}");
        game.update(start + 365100);
        expect(lines.size() == 1 && lines[0] == "W [Blazium test] level_complete: accepted, but level_complete has no field scroe. Did you mean score?",
               "the log names the misspelled field");
        expect(sent.size() == 5, "the next test follows right after the answer");
        answer(4, 202, "{\"ok\":true,\"rejected\":[{\"index\":0,\"code\":4158,\"message\":\"boss_killed is not registered.\"}],\"results\":[{\"index\":0,\"ok\":false}]}");
        game.update(start + 365200);
        expect(lines.size() == 2 && lines[1] == "W [Blazium test] boss_killed: refused. boss_killed is not registered.", "the log says why an event was refused");
        run("track", "{\"name\":\"four\"}", start + 366000);
        answer(5, 401, "{\"error\":{\"code\":4010,\"message\":\"Unknown build\"}}");
        game.update(start + 366100);
        game.update(start + 366200);
        expect(lines.size() == 3 && lines[2] == "W [Blazium test] four: not sent. Unknown build", "the log explains a wrong build");
        expect(sent.size() == 6, "a wrong build is not tried again for each frame");

        run("set_consent", "{\"analytics\":false}", start + 367000);
        game.update(start + 900000);
        expect(sent.size() == 6, "nothing is sent after consent is taken back");
        run("set_consent", "{\"analytics\":true}", start + 900000);
        run("configure_analytics", "{\"editor_test\":false}", start + 900000);
        run("track", "{\"name\":\"five\"}", start + 900000);
        expect(sent.size() == 6, "editor_test = false waits like a player's game");
        run("flush", "{}", start + 901000);
        expect(sent.size() == 7 && has(sent[6].body, "\"debug_build\":true") && !has(sent[6].body, "editor_test"), "and still says that it is a debug build");
        std::filesystem::remove_all(dir, ec);
    }

    // Play sessions: only a yes to the text that names them makes a record, and only such events say so.
    {
        const auto dir = std::filesystem::temp_directory_path() / ("blazium_defold_sessions_" + blazium::new_random_hex32());
        std::error_code ec;
        const int64_t start = 1798070400000LL;
        const std::string head = "{\"storage_dir\":\"" + dir.generic_string() + "\",\"app_id\":\"11111111-1111-4111-8111-111111111111\",\"build_id\":\"";
        std::vector<std::string> sent;
        auto has = [](const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; };
        auto count = [](const std::string& text, const std::string& part) {
            int n = 0;
            for (size_t at = text.find(part); at != std::string::npos; at = text.find(part, at + 1)) ++n;
            return n;
        };
        auto online = [&](blazium::Client& game) {
            game.set_http([&](const blazium::HttpRequest& request, std::function<void(const blazium::HttpResponse&)> done) {
                sent.push_back(request.body);
                blazium::HttpResponse r;
                r.status = 202;
                r.body = "{\"ok\":true,\"rejected\":[]}";
                done(r);
                return true;
            });
        };
        auto run = [&](blazium::Client& game, const std::string& name, const std::string& args, int64_t now) {
            blazium::CallInput input;
            input.table = "games";
            input.name = name;
            input.args_json = args;
            input.now_ms = now;
            return game.call(input, nullptr).data_json;
        };
        auto session_of = [&](const std::string& state) { return state.substr(state.find("\"session_id\":\"") + 14, 32); };
        // Sends all that waits, one request after the other.
        auto drain = [&](blazium::Client& game, int64_t now) {
            for (int i = 0; i < 4; ++i) {
                run(game, "flush", "{}", now);
                game.update(now);
            }
        };
        {
            blazium::Client game;
            online(game);
            run(game, "configure_analytics", head + "b1\"}", start);
            run(game, "start_session", "{}", start);
            run(game, "set_consent", "{\"analytics\":true}", start);
            run(game, "track", "{\"name\":\"old_yes\"}", start);
            for (int64_t s = 1; s <= 300; ++s) game.update(start + s * 1000);
            expect(!sent.empty() && !has(sent[0], "sessions_agreed") && !has(sent[0], "session_alive"), "a plain yes makes no play session record");
            for (const auto& body : sent) expect(!has(body, "session_alive"), "and no sign of life");
            const auto before = run(game, "analytics_state", "{}", start + 300000);
            expect(has(before, "\"consent_text\":0") && has(before, "\"play_session_agreed\":false"), "the state says so");

            // A session that ran under the old yes ends, and a new one starts.
            run(game, "start_session", "{\"force\":true}", start + 300000);
            const std::string old_id = session_of(run(game, "analytics_state", "{}", start + 300000));
            sent.clear();
            run(game, "set_consent", "{\"analytics\":true,\"consent_text\":2}", start + 310000);
            const auto after = run(game, "analytics_state", "{}", start + 310000);
            const std::string new_id = session_of(after);
            expect(old_id != new_id && has(after, "\"consent_text\":2") && has(after, "\"play_session_agreed\":true"), "the new yes starts a new session");
            run(game, "screen", "{\"screen\":\"cave\"}", start + 311000);
            drain(game, start + 312000);
            expect(sent.size() == 2, "agreed and other events go in two requests");
            expect(!has(sent[0], "sessions_agreed") && has(sent[0], old_id) && has(sent[0], "session_end") && !has(sent[0], new_id), "the old session is not agreed");
            expect(count(sent[1], "\"sessions_agreed\":true") == 1 && has(sent[1], new_id) && has(sent[1], "session_start") && !has(sent[1], old_id), "the new session is agreed");
            expect(!has(sent[0] + sent[1], "\"agreed\""), "the mark itself stays on the device");

            sent.clear();
            for (int64_t s = 313; s <= 369; ++s) game.update(start + s * 1000);
            expect(sent.empty(), "no sign of life in the first minute");
            for (int64_t s = 370; s <= 500; ++s) game.update(start + s * 1000);
            expect(sent.size() == 3, "then one a minute");
            const std::string alive = sent.empty() ? "" : sent[0].substr(sent[0].find("\"events\""));
            expect(has(sent[0], "\"sessions_agreed\":true") && has(alive, "\"session_alive\"") && has(alive, new_id) && has(alive, "\"properties\":{\"scene\":\"cave\"}"),
                   "the sign of life names the session and the screen");
            expect(!has(alive, "install_id") && !has(alive, "event_id") && !has(alive, "device_uid"), "and no installation");
            expect(has(run(game, "analytics_state", "{}", start + 500000), "\"queued\":0"), "it is never stored");

            // The same yes from a settings menu keeps the session and the text.
            run(game, "set_consent", "{\"analytics\":true}", start + 500000);
            expect(session_of(run(game, "analytics_state", "{}", start + 500000)) == new_id, "the same yes keeps the session");
            sent.clear();
            const std::string first_install = run(game, "device_uid", "{}", start + 500000);
            run(game, "reset_install_id", "{}", start + 500500);
            expect(session_of(run(game, "analytics_state", "{}", start + 500500)) != new_id, "a new install id begins a new session");
            drain(game, start + 501000);
            expect(count(sent[0], "session_end") == 1 && has(first_install, "device_uid"), "and ends the old one");
            for (int64_t s = 502; s <= 520; ++s) game.update(start + s * 1000);
            // The game is killed here: no end_session and no close.
        }
        sent.clear();
        {
            blazium::Client game;
            online(game);
            run(game, "configure_analytics", head + "b1\"}", start + 9000000);
            drain(game, start + 9000000);
            expect(sent.size() == 1 && has(sent[0], "\"sessions_agreed\":true") && has(sent[0], "\"ending\":\"recovered\"") && count(sent[0], "\"event\":") == 1,
                   "the next start closes the killed run");
            run(game, "start_session", "{}", start + 9000000);
            game.close(start + 9030000);
            expect(sent.size() == 1, "closing sends nothing");
        }
        sent.clear();
        {
            blazium::Client game;
            online(game);
            run(game, "configure_analytics", head + "b1\"}", start + 9100000);
            drain(game, start + 9100000);
            expect(sent.size() == 1 && has(sent[0], "\"seconds\":30") && !has(sent[0], "recovered") && has(sent[0], "\"sessions_agreed\":true"),
                   "a normal end waits on the disk and keeps its mark");
            run(game, "start_session", "{}", start + 9100000);
        }
        sent.clear();
        {
            blazium::Client game;
            online(game);
            run(game, "configure_analytics", head + "b2\"}", start + 9200000);
            drain(game, start + 9200000);
            for (const auto& body : sent) expect(!has(body, "recovered"), "an updated game does not close the run of the older build");
            run(game, "start_session", "{}", start + 9200000);
            drain(game, start + 9200000);
            sent.clear();
            run(game, "set_consent", "{\"analytics\":false}", start + 9201000);
            for (int64_t s = 1; s <= 300; ++s) game.update(start + 9201000 + s * 1000);
            expect(sent.empty(), "after a no nothing is sent, also no sign of life");
            run(game, "set_consent", "{\"analytics\":true}", start + 9600000);
            expect(has(run(game, "analytics_state", "{}", start + 9600000), "\"consent_text\":0"), "a later plain yes does not bring the old text back");
        }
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
        // The Apple defaults keep the login on this device. Only suggest sign-in where it can help.
        for (const bool allowed : { false, true }) {
            bugs.set_login_allowed(allowed);
            for (const char* method : { "report_bug", "save_bug_report" }) {
                const auto missing = bugs.call(games(method, "{\"message\":\"stuck\"}"), nullptr);
                expect(!missing.ok && missing.code == "BAD_REQUEST" && sent.empty(), "missing report setup stays local");
                expect(has(missing.message, "configure_analytics with app_id and build_id") && has(missing.message, method),
                       "the error identifies the call and required IDs");
                expect(has(missing.message, "or sign in") == allowed, "sign-in advice follows the login setting");
            }
        }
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

        // On macOS and iOS nobody checks who the server is, so the report goes without the account.
        bugs.set_login_allowed(false);
        result = bugs.call(games("report_bug", "{\"message\":\"m\"}"), nullptr);
        expect(result.ok && sent.back().url == "https://api.blazium.online/api/v1/public/bugs" && sent.back().authorization.empty() &&
                   !has(sent.back().body, "player-jwt"), "the guest route in place of the player route");
        bugs.set_login_allowed(true);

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

    // Reports without a connection.
    {
        const std::string app = "11111111-1111-4111-8111-111111111111";
        const auto dir = std::filesystem::temp_directory_path() / ("blazium_saved_" + blazium::new_random_hex32());
        std::filesystem::create_directories(dir);
        const auto shot = dir / "shot.jpg";
        std::ofstream(shot, std::ios::binary) << std::string("\xff\xd8\xff\n\0end", 8);
        // {"user_uid":"player-one"} and {"uid":"player-two"}
        const std::string one = "h.eyJ1c2VyX3VpZCI6InBsYXllci1vbmUifQ.s";
        const std::string two = "h.eyJ1aWQiOiJwbGF5ZXItdHdvIn0.s";
        auto games = [](const std::string& name, const std::string& args, int64_t now) {
            blazium::CallInput input;
            input.table = "games";
            input.name = name;
            input.args_json = args;
            input.now_ms = now;
            return input;
        };
        auto has = [](const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; };
        const int64_t start = 1790000000000;
        std::vector<blazium::HttpRequest> sent;
        blazium::HttpResponse reply;
        auto open = [&](blazium::Client& game) {
            game.set_storage_dir(dir.string());
            game.set_http([&](const blazium::HttpRequest& request, std::function<void(const blazium::HttpResponse&)> done) {
                sent.push_back(request);
                done(reply);
                return true;
            });
            game.call(games("configure_analytics", "{\"app_id\":\"" + app + "\",\"build_id\":\"build-7\"}", start), nullptr);
        };
        auto waiting = [&](blazium::Client& game, int count, int64_t now = 1790000000000) {
            return has(game.call(games("saved_bug_reports", "{}", now), nullptr).data_json, "\"waiting\":" + std::to_string(count) + "}");
        };
        {
            blazium::Client game;
            game.set_storage_dir(dir.string());
            expect(game.call(games("save_bug_report", "{\"message\":\"m\"}", start), nullptr).code == "BAD_REQUEST", "a guest's report needs the app and build id");
            open(game);
            expect(game.call(games("save_bug_report", "{\"message\":\" \"}", start), nullptr).code == "BAD_REQUEST", "a saved report needs a message");
            blazium::Result result = game.call(games("save_bug_report", "{\"message\":\"from a guest\",\"log\":\"l1\\nl2\",\"report_id\":\"0123456789abcdef\",\"screenshot_path\":\"" + shot.generic_u8string() + "\"}", start), nullptr);
            expect(result.ok && has(result.data_json, "\"waiting\":1") && has(result.data_json, "\"screenshot_missing\":\"\""), "kept with its picture");
            game.call(games("save_bug_report", "{\"message\":\"from a guest, again\",\"report_id\":\"0123456789abcdef\"}", start), nullptr);
            game.call(games("save_bug_report", "{\"message\":\"from a guest\",\"log\":\"l1\\nl2\",\"report_id\":\"0123456789abcdef\",\"screenshot_path\":\"" + shot.generic_u8string() + "\"}", start), nullptr);
            expect(waiting(game, 1), "the same report is kept once");
            game.call(games("restore_session", "{\"token\":\"" + one + "\",\"game_uid\":\"" + app + "\"}", start), nullptr);
            expect(game.call(games("save_bug_report", "{\"message\":\"from player one\"}", start), nullptr).ok && waiting(game, 2), "and one of a player");
            game.call(games("restore_session", "{\"token\":\"no-token\"}", start), nullptr);
            expect(game.call(games("save_bug_report", "{\"message\":\"m\"}", start), nullptr).code == "NOT_SAVED", "a player's report never becomes a guest's");
        }
        for (const auto& file : std::filesystem::directory_iterator(dir)) {
            std::ifstream in(file.path(), std::ios::binary);
            const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            expect(!has(text, "player-one") && !has(text, one), "the file names no account and holds no session");
        }
        {
            // The next start, still without a connection.
            blazium::Client game;
            open(game);
            reply.status = 0;
            for (int i = 0; i < 5; ++i) {
                game.update(start + i);
            }
            expect(sent.size() == 1 && waiting(game, 2), "one try, and all of them stay");
        }
        {
            blazium::Client game;
            open(game);
            sent.clear();
            reply.status = 503;
            for (int i = 0; i < 5; ++i) {
                game.update(start + i);
            }
            expect(sent.size() == 1 && waiting(game, 2), "the service is busy: it stays");
        }
        blazium::Client game;
        open(game);
        sent.clear();
        reply.status = 201;
        reply.body = "{\"data\":{\"bug_uid\":\"bug_9\"}}";
        for (int i = 0; i < 5; ++i) {
            game.update(start + i);
        }
        expect(sent.size() == 1 && waiting(game, 1), "the guest's report is sent, the player's waits");
        expect(sent[0].url == "https://api.blazium.online/api/v1/public/bugs" && sent[0].idempotency_key == "0123456789abcdef", "with its own id, on the guest route");
        expect(has(sent[0].body, "from a guest\r\n") && has(sent[0].body, "l1\nl2") && has(sent[0].body, std::string("\xff\xd8\xff\n\0end", 8)) && has(sent[0].body, "filename=\"screenshot.jpeg\""), "text, log and picture are whole");
        game.call(games("restore_session", "{\"token\":\"" + two + "\"}", start), nullptr);
        for (int i = 0; i < 5; ++i) {
            game.update(start + i);
        }
        expect(sent.size() == 1 && waiting(game, 1), "another player does not send it");
        // Where the login may not go out, the report of the player waits, and a new one is saved without the account.
        const auto sent_before = sent;
        game.set_login_allowed(false);
        game.call(games("restore_session", "{\"token\":\"" + one + "\"}", start), nullptr);
        sent.clear();
        for (int i = 0; i < 5; ++i) {
            game.update(start + i);
        }
        expect(sent.empty() && waiting(game, 1), "the player's report still waits");
        expect(game.call(games("save_bug_report", "{\"message\":\"no name\",\"report_id\":\"fedcba9876543210\"}", start), nullptr).ok && waiting(game, 2), "saved");
        game.call(games("report_bug", "{\"message\":\"now\"}", start), nullptr);
        game.call(games("bug_report_result", "{}", start), nullptr);
        for (int i = 0; i < 5; ++i) {
            game.update(start + i);
        }
        expect(sent.size() == 2 && sent[1].idempotency_key == "fedcba9876543210" && sent[1].authorization.empty() && waiting(game, 1), "and sent without it");
        {
            blazium::Client player;
            player.set_storage_dir((dir / "player").string());
            player.set_login_allowed(false);
            sent.clear();
            player.set_http([&](const blazium::HttpRequest& request, std::function<void(const blazium::HttpResponse&)>) { sent.push_back(request); return true; });
            player.call(games("restore_session", "{\"token\":\"" + one + "\",\"game_uid\":\"" + app + "\"}", start), nullptr);
            player.call(games("set_consent", "{\"analytics\":true}", start), nullptr);
            player.call(games("track", "{\"name\":\"jump\"}", start), nullptr);
            expect(player.call(games("flush", "{}", start), nullptr).code == "BAD_REQUEST" && sent.empty(), "events without a build id would need the login");
            player.set_login_allowed(true);
            player.call(games("flush", "{}", start), nullptr);
            expect(sent.size() == 1 && sent[0].authorization == "Bearer " + one, "they go out when the developer turned it on");
        }
        game.set_login_allowed(true);
        sent = sent_before;
        game.call(games("restore_session", "{\"token\":\"" + two + "\"}", start), nullptr);
        game.update(start);
        game.call(games("restore_session", "{\"token\":\"" + one + "\"}", start), nullptr);
        reply.status = 403;
        reply.body = "{\"error\":{\"message\":\"this account cannot send reports\"}}";
        for (int i = 0; i < 5; ++i) {
            game.update(start + i);
        }
        expect(sent.size() == 2 && sent[1].authorization == "Bearer " + one && has(sent[1].url, "/games/" + app + "/bugs"), "the player who wrote it does");
        expect(waiting(game, 0), "and a refusal is final");
        for (int i = 0; i < 5; ++i) {
            expect(game.call(games("save_bug_report", "{\"message\":\"m\"}", start), nullptr).ok, "five reports fit");
        }
        expect(game.call(games("save_bug_report", "{\"message\":\"m\"}", start), nullptr).code == "TOO_MANY_SAVED", "and no sixth");
        expect(waiting(game, 0, start + 8LL * 24 * 3600 * 1000), "after seven days they are gone");
        game.call(games("save_bug_report", "{\"message\":\"m\"}", start), nullptr);
        game.call(games("clear_saved_bug_reports", "{}", start), nullptr);
        expect(waiting(game, 0), "the game can delete them");
        blazium::CallInput web = games("save_bug_report", "{\"message\":\"m\"}", start);
        web.web = true;
        expect(game.call(web, nullptr).code == "NOT_SUPPORTED", "not in the browser");

        // The picture of the game.
        expect(has(game.call(games("take_bug_picture", "{}", start), nullptr).data_json, "\"state\":\"unavailable\"") && !game.picture_wanted(), "an engine that cannot read its picture");
        game.set_can_take_picture(true);
        game.call(games("take_bug_picture", "{}", start), nullptr);
        expect(game.picture_wanted(), "the engine is asked");
        std::vector<uint8_t> frame(2000 * 1001 * 4);
        for (int y = 0; y < 1001; ++y) {
            for (int x = 0; x < 2000; ++x) {
                uint8_t* pixel = &frame[(static_cast<size_t>(y) * 2000 + x) * 4];
                pixel[2] = x < 1000 ? 220 : 20; // red on the left
                pixel[1] = static_cast<uint8_t>(y * 255 / 1000);
                pixel[0] = (x / 40 + y / 40) % 2 ? 200 : 40;
            }
        }
        game.take_picture(frame.data(), 2000, 1001);
        const std::string state = game.call(games("bug_picture", "{}", start), nullptr).data_json;
        expect(has(state, "\"state\":\"ready\"") && has(state, "\"width\":1600,\"height\":800"), "it is made smaller");
        int pictures = 0;
        for (const auto& file : std::filesystem::directory_iterator(dir)) {
            if (has(file.path().filename().string(), "bug-picture-")) {
                ++pictures;
                std::ifstream in(file.path(), std::ios::binary);
                const std::string jpeg((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
                expect(jpeg.size() > 2000 && jpeg.size() < 2 * 1024 * 1024 && jpeg.compare(0, 3, "\xff\xd8\xff") == 0 && jpeg.compare(jpeg.size() - 2, 2, "\xff\xd9") == 0, "a whole JPEG");
                if (const char* keep = std::getenv("BLAZIUM_KEEP_PICTURE")) {
                    std::filesystem::copy_file(file.path(), keep, std::filesystem::copy_options::overwrite_existing);
                }
            }
        }
        expect(pictures == 1, "one picture");
        game.call(games("take_bug_picture", "{}", start), nullptr);
        game.take_picture(nullptr, 0, 0);
        expect(has(game.call(games("bug_picture", "{}", start), nullptr).data_json, "\"state\":\"unavailable\""), "no picture this time");
        for (const auto& file : std::filesystem::directory_iterator(dir)) {
            expect(!has(file.path().filename().string(), "bug-picture-"), "the old picture is deleted");
        }
        std::error_code ignored;
        std::filesystem::remove_all(dir, ignored);
    }

    if (g_failures != 0) {
        std::cerr << g_failures << " failure(s)\n";
        return EXIT_FAILURE;
    }
    std::cout << "blazium core tests passed\n";
    return EXIT_SUCCESS;
}

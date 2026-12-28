#include "core/blazium_api.hpp"

#include <cstdlib>
#include <functional>
#include <iostream>
#include <string>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace {

int g_failures = 0;

void expect(bool condition, const std::string& message) {
    if (!condition) {
        std::cerr << "FAIL " << message << "\n";
        ++g_failures;
    }
}

template <typename Fn>
Fn standin(const char* name) {
#ifdef _WIN32
    return reinterpret_cast<Fn>(reinterpret_cast<void*>(GetProcAddress(LoadLibraryA("blazium_api64.dll"), name)));
#else
    return reinterpret_cast<Fn>(dlsym(dlopen("libblazium_api.so", RTLD_NOW), name));
#endif
}

} // namespace

int main() {
    const auto last = standin<const char* (*)()>("standin_last");
    const auto callbacks = standin<int (*)()>("standin_callbacks");
    int web_calls = 0;
    blazium::Client client([&](const blazium::HttpRequest&) {
        ++web_calls;
        return blazium::HttpResponse();
    });
    auto call = [&](const char* table, const char* name, const char* args) {
        blazium::CallInput in;
        in.table = table;
        in.name = name;
        in.args_json = args;
        return client.call(in, nullptr);
    };

    client.set_storage_dir("fixture/player");
    // The first init fails. The library must not be asked for a player then.
    blazium::Result result = call("games", "init", "{}");
    expect(!result.ok && result.message == "no game.blaze", "init gives the reason of the library");
    client.update(1000);
    expect(std::string(last()).empty(), "no folder registration after failed init");
    expect(callbacks() == 0, "no callbacks before init");
    expect(call("games", "ownership", "{}").code == "not_initialized", "a call before init says so");

    expect(call("games", "init", "{}").ok, "init");
    const char* bug = R"({"message":"stuck","build_id":"b1","screenshot_path":"elsewhere/game.jpg"})";
#ifdef LEGACY_LIBRARY
    expect(std::string(last()).empty(), "an older library does not register a folder");
    result = call("games", "report_bug", bug);
    expect(result.ok && std::string(last()) == "ReportBug|stuck" &&
           result.data_json.find("cannot send a picture") != std::string::npos, "legacy report without a picture");
#else
    expect(std::string(last()) == "SetUserDir|fixture/player", "tell the launcher the storage folder after init");
    result = call("games", "report_bug", bug);
    const std::string first = last();
    expect(!result.ok && first == "ReportInGameBug|stuck|b1|elsewhere/game.jpg", "full report call");
    result = call("games", "report_bug", bug);
    // The SDK uses the same build and message to retain its report id until delivery.
    expect(result.ok && first == last(), "retry keeps the library's report identity inputs");
    expect(result.data_json.find("\"screenshot_missing\":\"outside_user_dir\"") != std::string::npos,
           "the launcher says why the picture was left out");
    client.set_storage_dir("fixture/changed");
    expect(std::string(last()) == "SetUserDir|fixture/changed", "register an updated storage folder");
    result = call("games", "bug_report_result", "{}");
    expect(result.ok && result.data_json.find("outside_user_dir") != std::string::npos &&
           result.data_json.find("bug-1") != std::string::npos, "polling retains the reason and ticket");
#endif
    client.update(1000);
    client.update(2000);
    expect(callbacks() == 2, "each frame runs the callbacks of the library");

    result = call("games", "is_signed_in", "{}");
    expect(result.ok && result.data_json.find("\"signed_in\":false") != std::string::npos &&
               result.data_json.find("\"login_url\":\"https://example.com\"") != std::string::npos,
           "is_signed_in: " + result.data_json);

    const struct { const char* table; const char* name; const char* args; const char* expected; } calls[] = {
        {"games", "start_login", "{}", "StartLogin"},
        {"games", "cancel_login", "{}", "CancelLogin"},
        {"games", "restore_session_from", "{\"token\":\"a\\\"b\"}", "RestoreSession|a\"b"},
        {"games", "sign_in_with_steam_ticket", "{\"ticket\":\"t1\"}", "SignInWithSteamTicket|t1"},
        {"games", "request_scoped_token", "{\"audience\":\"server\"}", "RequestToken|server"},
        {"games", "request_scoped_token", "{}", "RequestToken|lobby"},
        {"games", "forget_scoped_tokens", "{}", "ForgetTokens"},
        {"games", "bug_notices", "{}", "BugNotices"},
        {"games", "ack_bug_notices", "{\"uids\":[\"a\",\"b\"]}", "AckBugNotices|[\"a\",\"b\"]"},
        {"games", "patch_notices", "{}", "PatchNotices"},
        {"games", "ack_patch_notices", "{\"uids\":[\"c\"]}", "AckPatchNotices|[\"c\"]"},
        {"games", "ownership", "{\"edition\":\"gold\",\"listing_uid\":\"l\"}", "Ownership|gold|l"},
        {"games", "progress", "{}", "Progress"},
        {"games", "unlock_achievement", "{\"slug\":\"first\"}", "UnlockAchievement|first"},
        {"games", "set_stat", "{\"slug\":\"wins\",\"value\":5000000000}", "SetStat|wins|5000000000"},
        {"games", "set_presence", "{\"status\":\"In a match\"}", "SetPresence|In a match"},
        {"games", "transfer_item", "{\"item_ids\":[\"1\"],\"itemdef_id\":7,\"count\":2,\"direction\":\"in\",\"request_id\":\"r\"}", "TransferItem|[\"1\"]|7|2|in|r"},
        {"games", "socket_item", "{\"parent_id\":\"p\",\"child_id\":\"c\",\"index\":1,\"request_id\":\"r\"}", "SocketItem|p|c|1|r"},
        {"games", "unsocket_item", "{\"child_id\":\"c\",\"request_id\":\"r\"}", "UnsocketItem|c|r"},
        {"games", "set_item_stats", "{\"item_id\":\"i\",\"stats\":{\"a\":1},\"request_id\":\"r\"}", "SetItemStats|i|{\"a\":1}|r"},
        {"games", "server_unlock_achievement", "{\"server_key\":\"k\",\"user_uid\":\"u\",\"slug\":\"s\"}", "ServerUnlockAchievement|k|u|s"},
        {"games", "server_set_stat", "{\"server_key\":\"k\",\"user_uid\":\"u\",\"slug\":\"s\",\"value\":3}", "ServerSetStat|k|u|s|3"},
        {"games", "server_record_event", "{\"server_key\":\"k\",\"user_uid\":\"u\",\"name\":\"n\"}", "ServerRecordEvent|k|u|n"},
        {"games", "server_progress", "{\"server_key\":\"k\",\"user_uid\":\"u\"}", "ServerProgressRead|k|u"},
        {"lobby", "create_lobby", "{\"lobby_type\":\"relay\"}", "CreateLobby|relay"},
        {"lobby", "join_lobby", "{\"lobby_id\":\"l1\"}", "JoinLobby|l1"},
        {"lobby", "leave_lobby", "{}", "LeaveLobby"},
        {"ice", "fetch_ice", "{\"session_id\":\"s1\"}", "FetchIce|s1"},
        {"service", "lobby_token", "{}", "RequestToken|lobby"},
    };
    for (const auto& one : calls) {
        result = call(one.table, one.name, one.args);
        expect(result.ok && std::string(last()) == one.expected,
               std::string(one.name) + ": " + last() + " " + result.code + " " + result.message);
    }

    result = call("games", "request_scoped_token", "{\"audience\":\"server\"}");
    expect(result.data_json.find("\"token\":\"T\"") != result.data_json.rfind("\"token\":\"T\""), "the token is in both places: " + result.data_json);
    expect(call("games", "request_scoped_token", "{\"audience\":\"bad\"}").code == "bad_audience", "a refusal keeps its code");
    result = call("games", "display_name", "{}");
    expect(result.data_json.find("\"display_name\":\"A \\\"B\\\"\"") != std::string::npos && result.data_json.find("avatar_url") == std::string::npos,
           "the player: " + result.data_json);
    expect(call("games", "export_session", "{}").data_json == "{\"jwt\":\"the-session\"}", "export_session");
    expect(call("games", "use_item", "{\"item_id\":\"i\"}").code == "library_too_old", "a missing function");
    expect(call("games", "merge_status", "{}").code == "not_supported", "no such call in the library");
    expect(web_calls == 0, "after init the library does the work, not the extension");

    // The Scripted API: the library gives the token, the extension sends the call.
    std::vector<blazium::HttpRequest> sent;
    int status = 401;
    client.set_http([&](const blazium::HttpRequest& request, std::function<void(const blazium::HttpResponse&)> done) {
        sent.push_back(request);
        blazium::HttpResponse answer;
        answer.status = status;
        answer.body = "{}";
        status = 200;
        done(answer);
        return true;
    });
    expect(call("sapi", "invoke", "{\"logic\":\"best\",\"game_uid\":\"g\"}").ok && std::string(last()) == "RequestToken|sapi", "asks the library for a token");
    expect(sent.size() == 1 && sent[0].url == "https://sapi.blazium.online/v1/g/best" && sent[0].authorization == "Bearer T", "sends the call with it");
    client.update(2500);
    expect(sent.size() == 2 && sent[1].idempotency_key == sent[0].idempotency_key, "a 401 gets a new token and one more try");
    client.update(2600);
    expect(call("sapi", "result", "{\"id\":1}").data_json.find("\"status\":200") != std::string::npos, "the answer");
    expect(call("lobby", "send_action", "{}").code == "not_supported", "the lobby has no connection, also with the library");
    {
        // With a connection, the extension opens it and the library only gives the token.
        struct Closed : blazium::LobbySocket {
            bool open(const std::string&) override { return false; }
            bool send(const std::string&) override { return false; }
            bool next(blazium::SocketEvent&) override { return false; }
            void close() override {}
        } socket;
        client.set_lobby_socket(&socket);
        call("games", "configure_analytics", "{\"app_id\":\"g\"}");
        sent.clear();
        expect(call("lobby", "create_lobby", "{\"lobby_type\":\"relay\"}").data_json.find("\"pending\":true") != std::string::npos &&
                   std::string(last()) == "RequestToken|lobby", "asks the library for a lobby token");
        expect(sent.size() == 1 && sent[0].url == "https://api.blazium.online/api/v1/private/lobbies" && sent[0].authorization == "Bearer T", "and asks for the way in with it");
        client.set_lobby_socket(nullptr);
    }
    client.set_http(blazium::HttpStart());

    expect(call("games", "logout", "{}").ok && std::string(last()) == "Logout", "logout");
    expect(call("games", "shutdown", "{}").ok && std::string(last()) == "Shutdown", "shutdown");
    const int before = callbacks();
    client.update(3000);
    expect(callbacks() == before, "no callbacks after shutdown");

    if (g_failures != 0) {
        std::cerr << g_failures << " failure(s)\n";
        return EXIT_FAILURE;
    }
    std::cout << "blazium library tests passed\n";
    return EXIT_SUCCESS;
}

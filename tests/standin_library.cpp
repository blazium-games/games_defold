// A stand-in for blazium_api. It has the names and arguments of blazium_api_flat.h and nothing else, so a
// call with an invented name fails in the tests as it does in a game. Each function writes down its call.
#include <cstdint>
#include <cstdio>
#include <string>

#ifdef _WIN32
#define API extern "C" __declspec(dllexport)
#else
#define API extern "C" __attribute__((visibility("default")))
#endif

namespace {
std::string g_last;
std::string g_answer;
int g_callbacks = 0;
bool g_logged_on = false;

std::string show(const char* value) { return value ? value : "(null)"; }
std::string show(int64_t value) { return std::to_string(value); }

template <typename... Args>
const char* note(const char* name, Args... args) {
    g_last = name;
    ((g_last += "|" + show(args)), ...);
    g_answer = "{\"ok\":true}";
    return g_answer.c_str();
}
} // namespace

// For the test only.
API const char* standin_last() { return g_last.c_str(); }
API int standin_callbacks() { return g_callbacks; }

API int BlaziumAPI_InitFlat(char (*err)[1024]) {
    // Fill the whole buffer: a caller that gives less than 1024 bytes breaks here.
    for (char& c : *err) { c = 'x'; }
    std::snprintf(*err, sizeof(*err), "%s", "no game.blaze");
    static int calls = 0;
    return calls++ == 0 ? 4 : 0;
}
#ifndef LEGACY_LIBRARY
API const char* BlaziumAPI_SetUserDir(const char* path) { return note("SetUserDir", path); }
API const char* BlaziumAPI_ReportInGameBug(const char* message, const char*, const char*, const char*,
                                          const char*, const char* build, const char* picture) {
    note("ReportInGameBug", message, build, picture);
    static int attempts = 0;
    if (++attempts == 1) {
        return R"({"ok":false,"code":"NETWORK","error":"offline"})";
    }
    return R"({"ok":true,"bug_uid":"bug-1","screenshot_missing":"outside_user_dir"})";
}
#else
API const char* BlaziumAPI_ReportBug(const char* message, const char*, const char*, const char*, const char*) {
    note("ReportBug", message);
    return R"({"ok":true,"bug_uid":"bug-old"})";
}
#endif

API void BlaziumAPI_Shutdown() { note("Shutdown"); }
API void BlaziumAPI_RunCallbacks() { ++g_callbacks; }
API int BlaziumAPI_IBlaziumUser_BLoggedOn() { return g_logged_on ? 1 : 0; }
API const char* BlaziumAPI_IBlaziumUser_GetUserUid() { return "user-1"; }
API const char* BlaziumAPI_IBlaziumUser_GetDisplayName() { return "A \"B\""; }
API const char* BlaziumAPI_IBlaziumUser_GetAvatarUrl() { return ""; }
API const char* BlaziumAPI_IBlaziumUser_GetUsername() { return "ab"; }
API const char* BlaziumAPI_IBlaziumUser_GetGameUid() { return "game-1"; }
API const char* BlaziumAPI_CreateLobby(const char* type) { return note("CreateLobby", type); }
API const char* BlaziumAPI_JoinLobby(const char* id) { return note("JoinLobby", id); }
API const char* BlaziumAPI_FetchIce(const char* id) { return note("FetchIce", id); }
API const char* BlaziumAPI_LeaveLobby() { return note("LeaveLobby"); }
API const char* BlaziumAPI_RequestToken(const char* audience) {
    note("RequestToken", audience);
    if (std::string(audience) == "bad") {
        return "{\"ok\":false,\"code\":\"bad_audience\",\"error\":\"no such audience\"}";
    }
    return "{\"ok\":true,\"token\":\"T\",\"expires_in\":600}";
}
API void BlaziumAPI_ForgetTokens() { note("ForgetTokens"); }
API const char* BlaziumAPI_StartLogin() { g_logged_on = true; return note("StartLogin"); }
API const char* BlaziumAPI_LoginState() { return "{\"ok\":true,\"state\":\"waiting\",\"login_url\":\"https://example.com\"}"; }
API const char* BlaziumAPI_CancelLogin() { return note("CancelLogin"); }
API const char* BlaziumAPI_Logout() { g_logged_on = false; return note("Logout"); }
API const char* BlaziumAPI_ExportSession() { note("ExportSession"); return "the-session"; }
API const char* BlaziumAPI_RestoreSession(const char* token) { return note("RestoreSession", token); }
API const char* BlaziumAPI_SignInWithSteamTicket(const char* ticket) { return note("SignInWithSteamTicket", ticket); }
API const char* BlaziumAPI_BugNotices() { return note("BugNotices"); }
API const char* BlaziumAPI_AckBugNotices(const char* uids) { return note("AckBugNotices", uids); }
API const char* BlaziumAPI_Ownership(const char* edition, const char* listing) { return note("Ownership", edition, listing); }
API const char* BlaziumAPI_UnlockAchievement(const char* slug) { return note("UnlockAchievement", slug); }
API const char* BlaziumAPI_SetStat(const char* slug, int64_t value) { return note("SetStat", slug, value); }
API const char* BlaziumAPI_Progress() { return note("Progress"); }
API const char* BlaziumAPI_SetPresence(const char* status) { return note("SetPresence", status); }
API const char* BlaziumAPI_PatchNotices() { return note("PatchNotices"); }
API const char* BlaziumAPI_AckPatchNotices(const char* uids) { return note("AckPatchNotices", uids); }
API const char* BlaziumAPI_TransferItem(const char* ids, int64_t def, int64_t count, const char* direction, const char* request) {
    return note("TransferItem", ids, def, count, direction, request);
}
API const char* BlaziumAPI_SocketItem(const char* parent, const char* child, int64_t index, const char* request) {
    return note("SocketItem", parent, child, index, request);
}
API const char* BlaziumAPI_UnsocketItem(const char* child, const char* request) { return note("UnsocketItem", child, request); }
API const char* BlaziumAPI_SetItemStats(const char* item, const char* stats, const char* request) { return note("SetItemStats", item, stats, request); }
// BlaziumAPI_UseItem is left out on purpose: an older library may miss a function.
API const char* BlaziumGameServer_UnlockAchievement(const char* key, const char* user, const char* slug) {
    return note("ServerUnlockAchievement", key, user, slug);
}
API const char* BlaziumGameServer_SetStat(const char* key, const char* user, const char* slug, int64_t value) {
    return note("ServerSetStat", key, user, slug, value);
}
API const char* BlaziumGameServer_RecordEvent(const char* key, const char* user, const char* name) {
    return note("ServerRecordEvent", key, user, name);
}
API const char* BlaziumAPI_ServerProgressRead(const char* key, const char* user) { return note("ServerProgressRead", key, user); }

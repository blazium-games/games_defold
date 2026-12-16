// Copyright 2020-2026 The Defold Foundation
// Copyright 2014-2020 King
// Copyright 2009-2014 Ragnar Svensson, Christian Murray
// Licensed under the Defold License version 1.0 (the "License"); you may not use
// this file except in compliance with the License.
//
// You may obtain a copy of the License, together with FAQs at
// https://www.defold.com/license

#include "blazium_api.hpp"

#include <chrono>
#include <sstream>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#elif !defined(__EMSCRIPTEN__)
#include <dlfcn.h>
#endif

namespace blazium {
namespace {

constexpr Spec kSpecs[] = {
    {"games", "adopt_bridge_session", WebPolicy::Local, ""},
    {"games", "start_login", WebPolicy::Call, "auth.promptSignIn"},
    {"games", "cancel_login", WebPolicy::Local, ""},
    {"games", "session_expiry", WebPolicy::Local, ""},
    {"games", "is_signed_in", WebPolicy::Call, "auth.getState"},
    {"games", "refresh_session", WebPolicy::Call, "auth.getState"},
    {"games", "restore_session_from", WebPolicy::Call, "auth.getState"},
    {"games", "restore_session", WebPolicy::Call, "auth.getState"},
    {"games", "logout", WebPolicy::Call, "auth.logout"},
    {"games", "request_chat_token", WebPolicy::Call, "chat.token"},
    {"games", "merge_status", WebPolicy::Unsupported, ""},
    {"games", "sign_in_with_steam_ticket", WebPolicy::Unsupported, ""},
    {"games", "report_bug", WebPolicy::Call, "bugs.report"},
    {"games", "bug_notices", WebPolicy::Call, "bugs.notices"},
    {"games", "ack_bug_notices", WebPolicy::Call, "bugs.ack"},
    {"games", "ownership", WebPolicy::Call, "player.ownership"},
    {"games", "progress", WebPolicy::Call, "player.progress"},
    {"games", "set_presence", WebPolicy::Call, "social.setPresence"},
    {"games", "patch_notices", WebPolicy::Call, "patches.notices"},
    {"games", "ack_patch_notices", WebPolicy::Call, "patches.ack"},
    {"games", "transfer_item", WebPolicy::Call, "player.transfer"},
    {"games", "socket_item", WebPolicy::Unsupported, ""},
    {"games", "unsocket_item", WebPolicy::Unsupported, ""},
    {"games", "set_item_stats", WebPolicy::Unsupported, ""},
    {"games", "use_item", WebPolicy::Unsupported, ""},
    {"games", "unlock_achievement", WebPolicy::Call, "player.achievement"},
    {"games", "set_stat", WebPolicy::Call, "player.stat"},
    {"games", "record_event", WebPolicy::Call, "player.event"},
    {"games", "queue_event", WebPolicy::Call, "player.event"},
    {"games", "flush_events", WebPolicy::Call, "player.events"},
    {"games", "device_uid", WebPolicy::Local, ""},
    {"games", "record_standard_events", WebPolicy::Call, "player.events"},
    {"games", "record_standard_batch", WebPolicy::Call, "player.events"},
    {"games", "apply_lobby_presence", WebPolicy::Call, "social.setPresence"},
    {"games", "server_unlock_achievement", WebPolicy::Unsupported, ""},
    {"games", "server_set_stat", WebPolicy::Unsupported, ""},
    {"games", "server_record_event", WebPolicy::Unsupported, ""},
    {"games", "server_progress", WebPolicy::Unsupported, ""},
    {"games", "request_scoped_token", WebPolicy::Token, ""},
    {"games", "forget_scoped_tokens", WebPolicy::Local, ""},
    {"games", "init", WebPolicy::Call, "lifecycle.ready"},
    {"games", "init_server", WebPolicy::Unsupported, ""},
    {"games", "shutdown", WebPolicy::Call, "lifecycle.gameplayStop"},
    {"games", "poll", WebPolicy::Local, ""},
    {"games", "is_ready", WebPolicy::Local, ""},
    {"games", "is_server", WebPolicy::Unsupported, ""},
    {"games", "logged_on", WebPolicy::Call, "auth.getState"},
    {"games", "user_uid", WebPolicy::Call, "auth.getState"},
    {"games", "display_name", WebPolicy::Call, "auth.getState"},
    {"games", "avatar_url", WebPolicy::Call, "auth.getState"},
    {"games", "username", WebPolicy::Call, "auth.getState"},
    {"games", "game_uid", WebPolicy::Local, ""},
    {"games", "export_session", WebPolicy::Unsupported, ""},
    {"lobby", "create_lobby", WebPolicy::Token, ""},
    {"lobby", "join_lobby", WebPolicy::Token, ""},
    {"lobby", "list_lobbies", WebPolicy::Call, "lobby.config"},
    {"lobby", "subscribe_lobbies", WebPolicy::Call, "lobby.config"},
    {"lobby", "send_action", WebPolicy::Call, "lobby.send"},
    {"lobby", "start_game", WebPolicy::Call, "lobby.start"},
    {"lobby", "set_ready", WebPolicy::Call, "lobby.ready"},
    {"lobby", "kick", WebPolicy::Call, "lobby.kick"},
    {"lobby", "send_chat", WebPolicy::Call, "lobby.chat"},
    {"lobby", "get_lobby_data", WebPolicy::Call, "lobby.data"},
    {"lobby", "current_lobby_id", WebPolicy::Local, ""},
    {"lobby", "my_peer_id", WebPolicy::Local, ""},
    {"lobby", "is_open", WebPolicy::Local, ""},
    {"lobby", "leave_lobby", WebPolicy::Call, "lobby.forget"},
    {"lobby", "forget_session", WebPolicy::Call, "lobby.forget"},
    {"ice", "set_ice_enabled", WebPolicy::Local, ""},
    {"ice", "cancel_ice_hold", WebPolicy::Local, ""},
    {"ice", "forget_session", WebPolicy::Call, "lobby.forget"},
    {"ice", "hold_ice", WebPolicy::Local, ""},
    {"ice", "note_lobby", WebPolicy::Local, ""},
    {"ice", "fetch_ice", WebPolicy::Call, "lobby.iceServers"},
    {"ice", "signal_url", WebPolicy::Local, ""},
    {"ice", "user_from_jwt", WebPolicy::Local, ""},
    {"ice", "player_id", WebPolicy::Local, ""},
    {"sapi", "invoke", WebPolicy::Call, "sapi.call"},
    {"sapi", "call_logic", WebPolicy::Call, "sapi.call"},
    {"sapi", "get_public_config", WebPolicy::Call, "sapi.call"},
    {"service", "is_web_bridged", WebPolicy::Local, ""},
    {"service", "is_initialized", WebPolicy::Local, ""},
    {"service", "server_now", WebPolicy::Call, "time.now"},
    {"service", "prompt_sign_in", WebPolicy::Call, "auth.promptSignIn"},
    {"service", "gameplay_start", WebPolicy::Call, "lifecycle.gameplayStart"},
    {"service", "gameplay_stop", WebPolicy::Call, "lifecycle.gameplayStop"},
    {"service", "game_ready", WebPolicy::Call, "lifecycle.ready"},
    {"service", "call_service", WebPolicy::Call, ""},
    {"service", "lobby_token", WebPolicy::Call, "lobby.token"},
    {"service", "ice_servers", WebPolicy::Call, "lobby.iceServers"},
    {"service", "handle_event", WebPolicy::Local, ""},
    {"service", "parse_launch_context", WebPolicy::Local, ""},
    {"blazium", "set_listener", WebPolicy::Local, ""},
};

const char* kEvents[] = {
    "ready",
    "auth.changed",
    "lobby.credentials_invalidated",
    "wallet.updated",
    "focus.gained",
    "focus.lost",
    "lifecycle.visible",
    "lifecycle.hidden",
    "net.online",
    "net.offline",
    "overlay.changed",
    "launch.intent",
    "audio.host_mute",
    "lifecycle.fullscreen",
};

const char* kRequired[] = {
    "games.adopt_bridge_session", "games.start_login", "games.cancel_login", "games.session_expiry",
    "games.is_signed_in", "games.refresh_session", "games.restore_session_from", "games.restore_session",
    "games.logout", "games.request_chat_token", "games.merge_status", "games.sign_in_with_steam_ticket",
    "games.report_bug", "games.bug_notices", "games.ack_bug_notices", "games.ownership", "games.progress",
    "games.set_presence", "games.patch_notices", "games.ack_patch_notices", "games.transfer_item",
    "games.socket_item", "games.unsocket_item", "games.set_item_stats", "games.use_item",
    "games.unlock_achievement", "games.set_stat", "games.record_event", "games.queue_event",
    "games.flush_events", "games.device_uid", "games.record_standard_events", "games.record_standard_batch",
    "games.apply_lobby_presence", "games.server_unlock_achievement", "games.server_set_stat",
    "games.server_record_event", "games.server_progress", "games.request_scoped_token",
    "games.forget_scoped_tokens", "games.init", "games.init_server", "games.shutdown", "games.poll",
    "games.is_ready", "games.is_server", "games.logged_on", "games.user_uid", "games.display_name",
    "games.avatar_url", "games.username", "games.game_uid", "games.export_session",
    "lobby.create_lobby", "lobby.join_lobby", "lobby.list_lobbies", "lobby.subscribe_lobbies",
    "lobby.send_action", "lobby.start_game", "lobby.set_ready", "lobby.kick", "lobby.send_chat",
    "lobby.get_lobby_data", "lobby.current_lobby_id", "lobby.my_peer_id", "lobby.is_open",
    "lobby.leave_lobby", "lobby.forget_session",
    "ice.set_ice_enabled", "ice.cancel_ice_hold", "ice.forget_session", "ice.hold_ice", "ice.note_lobby",
    "ice.fetch_ice", "ice.signal_url", "ice.user_from_jwt", "ice.player_id",
    "sapi.invoke", "sapi.call_logic", "sapi.get_public_config",
    "service.is_web_bridged", "service.is_initialized", "service.server_now", "service.prompt_sign_in",
    "service.gameplay_start", "service.gameplay_stop", "service.game_ready", "service.call_service",
    "service.lobby_token", "service.ice_servers", "service.handle_event", "service.parse_launch_context",
    "blazium.set_listener",
};

Result fail(const std::string& code, const std::string& message, bool retryable = false) {
    Result result;
    result.ok = false;
    result.code = code;
    result.message = message;
    result.retryable = retryable;
    return result;
}

Result ok_data(const std::string& data) {
    Result result;
    result.ok = true;
    result.data_json = data.empty() ? "{}" : data;
    return result;
}

std::string json_escape(const std::string& value) {
    std::string out;
    out.reserve(value.size());
    for (char c : value) {
        switch (c) {
        case '\\': out += "\\\\"; break;
        case '"': out += "\\\""; break;
        case '\n': out += "\\n"; break;
        default: out += c; break;
        }
    }
    return out;
}

std::string field(const std::string& json, const std::string& key) {
    const std::string needle = "\"" + key + "\"";
    const auto at = json.find(needle);
    if (at == std::string::npos) {
        return "";
    }
    const auto colon = json.find(':', at + needle.size());
    if (colon == std::string::npos) {
        return "";
    }
    auto value = json.find_first_not_of(" \t\r\n", colon + 1);
    if (value == std::string::npos) {
        return "";
    }
    if (json[value] == '"') {
        std::string out;
        for (size_t i = value + 1; i < json.size(); ++i) {
            if (json[i] == '\\' && i + 1 < json.size()) {
                out += json[++i];
                continue;
            }
            if (json[i] == '"') {
                break;
            }
            out += json[i];
        }
        return out;
    }
    const auto end = json.find_first_of(",}", value);
    return json.substr(value, end == std::string::npos ? std::string::npos : end - value);
}

bool blocked_namespace(const std::string& method) {
    return method.rfind("ads.", 0) == 0 || method.rfind("commerce.", 0) == 0 || method.rfind("ugc.", 0) == 0;
}

} // namespace

std::string Result::json() const {
    if (ok) {
        return std::string("{\"ok\":true,\"data\":") + data_json + "}";
    }
    return std::string("{\"ok\":false,\"error\":{\"code\":\"") + json_escape(code) + "\",\"message\":\"" +
           json_escape(message) + "\",\"retryable\":" + (retryable ? "true" : "false") + "}}";
}

int spec_count() { return static_cast<int>(sizeof(kSpecs) / sizeof(kSpecs[0])); }

const Spec& spec_at(int index) { return kSpecs[index]; }

const Spec* find_spec(const std::string& table, const std::string& name) {
    for (const Spec& spec : kSpecs) {
        if (table == spec.table && name == spec.name) {
            return &spec;
        }
    }
    return nullptr;
}

bool registry_complete() {
    for (const char* required : kRequired) {
        const std::string full = required;
        const auto dot = full.find('.');
        if (dot == std::string::npos || find_spec(full.substr(0, dot), full.substr(dot + 1)) == nullptr) {
            return false;
        }
    }
    return spec_count() == static_cast<int>(sizeof(kRequired) / sizeof(kRequired[0]));
}

std::string token_url(const std::string& origin, const std::string& discord_app_id) {
    if (!discord_app_id.empty()) {
        return "https://" + discord_app_id + ".discordsays.com/.proxy/blazium/token";
    }
    if (origin.rfind("https://", 0) != 0) {
        return "";
    }
    return origin + "/blazium/token";
}

bool allowed_audience(const std::string& audience) {
    return audience == "sapi" || audience == "lobby";
}

void TokenCache::put(const std::string& audience, const std::string& token, int expires_in_seconds, int64_t now_ms) {
    const int margin = expires_in_seconds > 120 ? 60 : expires_in_seconds / 2;
    const int64_t until = now_ms + static_cast<int64_t>(expires_in_seconds - margin) * 1000;
    for (Entry& entry : entries_) {
        if (entry.audience == audience) {
            entry.token = token;
            entry.until_ms = until;
            return;
        }
    }
    entries_.push_back(Entry{audience, token, until});
}

bool TokenCache::get(const std::string& audience, int64_t now_ms, std::string& token) const {
    for (const Entry& entry : entries_) {
        if (entry.audience == audience && now_ms < entry.until_ms) {
            token = entry.token;
            return true;
        }
    }
    return false;
}

void TokenCache::forget() {
    entries_.clear();
    ++generation_;
}

SapiAttempt sapi_attempt(int status, int attempt, int max_retries) {
    SapiAttempt out;
    const bool retryable = status == 429 || status == 500 || status == 502 || status == 503 || status == 0;
    out.retry = retryable && attempt < max_retries;
    out.send = attempt == 0 || out.retry;
    out.delay_ms = out.retry ? (200 * (1 << attempt)) : 0;
    if (attempt > 0 && !retryable) {
        out.send = false;
    }
    return out;
}

std::string new_idempotency_key() {
    const auto now = std::chrono::steady_clock::now().time_since_epoch().count();
    std::ostringstream stream;
    stream << std::hex << now;
    return stream.str();
}

std::string encode_envelope(const Envelope& envelope) {
    std::ostringstream stream;
    stream << "{\"v\":" << envelope.v << ",\"id\":\"" << json_escape(envelope.id) << "\",\"ts\":" << envelope.ts
           << ",\"layer\":\"" << json_escape(envelope.layer) << "\",\"op\":\"" << json_escape(envelope.op)
           << "\",\"lobby\":\"" << json_escape(envelope.lobby) << "\",\"payload\":" << envelope.payload_json << "}";
    return stream.str();
}

bool decode_envelope(const std::string& frame, Envelope& out) {
    if (frame.find("\"v\"") == std::string::npos || frame.find("\"op\"") == std::string::npos) {
        return false;
    }
    out = Envelope{};
    out.id = field(frame, "id");
    out.op = field(frame, "op");
    out.layer = field(frame, "layer");
    out.lobby = field(frame, "lobby");
    const auto payload = frame.find("\"payload\"");
    if (payload != std::string::npos) {
        const auto colon = frame.find(':', payload);
        if (colon != std::string::npos) {
            out.payload_json = frame.substr(frame.find_first_not_of(" \t", colon + 1));
            if (!out.payload_json.empty() && out.payload_json.back() == '}') {
                out.payload_json.pop_back();
            }
        }
    }
    return !out.op.empty();
}

LobbySession::LobbySession(std::function<void(const std::string&)> send) : send_(std::move(send)) {}

void LobbySession::admit(const std::string& ticket, const std::string& lobby_id) {
    ticket_ = ticket;
    lobby_id_ = lobby_id;
}

std::string LobbySession::send_op(const std::string& op, const std::string& payload_json, int64_t now_ms) {
    Envelope envelope;
    envelope.id = std::to_string(next_id_++);
    envelope.ts = now_ms;
    envelope.op = op;
    envelope.lobby = lobby_id_;
    envelope.payload_json = payload_json.empty() ? "{}" : payload_json;
    const std::string frame = encode_envelope(envelope);
    if (send_) {
        send_(frame);
    }
    return frame;
}

void LobbySession::on_frame(const std::string& frame) {
    Envelope envelope;
    if (decode_envelope(frame, envelope)) {
        inbound_.push_back(envelope);
    }
}

const char* const* event_names() { return kEvents; }

int event_count() { return static_cast<int>(sizeof(kEvents) / sizeof(kEvents[0])); }

bool Client::known_event(const std::string& event) {
    for (const char* name : kEvents) {
        if (event == name) {
            return true;
        }
    }
    return false;
}

Client::Client(HttpSend send)
    : send_(std::move(send)), lobby_([](const std::string&) {}) {
    if (!send_) {
        send_ = [](const HttpRequest& request) {
            HttpResponse response;
            response.status = 0;
            response.body = request.url;
            return response;
        };
    }
}

void Client::set_listener(std::function<void(const std::string&, const std::string&)> listener) {
    listener_ = std::move(listener);
}

void Client::set_socket(SocketSend socket) {
    socket_ = std::move(socket);
}

Result Client::connect_lobby(const CallInput& in) {
#if defined(__EMSCRIPTEN__)
    (void)in;
    return fail("NO_HOST", "the play page opens the lobby socket");
#else
    std::string lobby_id = field(in.args_json, "lobby_id");
    if (lobby_id.empty()) {
        lobby_id = field(in.args_json, "lobby");
    }
    HttpRequest admit;
    admit.method = "POST";
    admit.authorization = "Bearer " + connect_jwt_;
    if (lobby_id.empty()) {
        admit.url = "https://api.blazium.online/api/v1/private/lobbies";
        admit.body = std::string("{\"game_uid\":\"") + connect_game_uid_ + "\"}";
    } else {
        admit.url = "https://api.blazium.online/api/v1/private/lobbies/" + connect_game_uid_ + "/join";
        admit.body = std::string("{\"game_uid\":\"") + connect_game_uid_ + "\",\"lobby_id\":\"" + lobby_id + "\"}";
    }
    const HttpResponse admitted = send_(admit);
    const std::string ticket = field(admitted.body, "ticket");
    if (admitted.status < 200 || admitted.status >= 300 || ticket.empty()) {
        return fail("request_failed", admitted.body.empty() ? "the lobby did not admit this player" : admitted.body, true);
    }
    const std::string admitted_id = field(admitted.body, "lobby_id");
    if (lobby_id.empty() && !admitted_id.empty()) {
        lobby_id = admitted_id;
    }
    const std::string frame = lobby_.send_op(in.name, in.args_json, in.now_ms);
    bool sent = false;
    if (socket_) {
        std::string inbound;
        const std::string auth = std::string("{\"v\":1,\"id\":\"0\",\"ts\":") + std::to_string(in.now_ms) +
                                  ",\"layer\":\"data\",\"op\":\"auth\",\"lobby\":\"\",\"payload\":{\"ticket\":\"" + ticket +
                                  "\",\"game_uid\":\"" + connect_game_uid_ + "\"}}";
        sent = socket_("wss://lobby.blazium.online/", "", auth, inbound);
        if (sent) {
            sent = socket_("wss://lobby.blazium.online/", "", frame, inbound);
        }
    }
    return ok_data(std::string("{\"ticket\":\"") + json_escape(ticket) + "\",\"lobby\":\"" + json_escape(lobby_id) +
                   "\",\"frame\":\"" + json_escape(frame) + "\",\"socket\":" + (sent ? "true" : "false") + "}");
#endif
}

void Client::emit(const std::string& event, const std::string& json) {
    if (listener_ && known_event(event)) {
        listener_(event, json);
    }
}

namespace {

void* native_symbol(const char* name) {
    static void* library = nullptr;
    static bool tried = false;
    if (!tried) {
        tried = true;
#ifdef _WIN32
        library = reinterpret_cast<void*>(LoadLibraryA("blazium_api64.dll"));
#elif defined(__EMSCRIPTEN__)
        library = nullptr;
#else
        library = dlopen("libblazium_api.so", RTLD_NOW);
#endif
    }
    if (library == nullptr || name == nullptr) {
        return nullptr;
    }
#ifdef _WIN32
    return reinterpret_cast<void*>(GetProcAddress(static_cast<HMODULE>(library), name));
#elif defined(__EMSCRIPTEN__)
    return nullptr;
#else
    return dlsym(library, name);
#endif
}

Result call_native(const CallInput& in) {
    if (native_symbol("BlaziumAPI_InitFlat") == nullptr && native_symbol("BlaziumAPI_StartLogin") == nullptr) {
        // Probe one export. A missing library and a library with neither symbol both refuse.
        static bool loaded = false;
        static bool checked = false;
        if (!checked) {
            checked = true;
#ifdef _WIN32
            loaded = LoadLibraryA("blazium_api64.dll") != nullptr;
#elif defined(__EMSCRIPTEN__)
            loaded = false;
#else
            loaded = dlopen("libblazium_api.so", RTLD_NOW) != nullptr;
#endif
        }
        if (!loaded) {
            return fail("library_not_loaded", "blazium_api is not loaded");
        }
    }
    if (in.table == "games" && in.name == "init") {
        using Init = int (*)(void*);
        auto fn = reinterpret_cast<Init>(native_symbol("BlaziumAPI_InitFlat"));
        if (fn == nullptr) {
            return fail("library_too_old", "BlaziumAPI_InitFlat is missing");
        }
        char err[256] = {};
        const int code = fn(err);
        if (code != 0) {
            return fail("FailedGeneric", err[0] ? err : "init failed");
        }
        return ok_data("{}");
    }
    const std::string symbol = std::string("BlaziumAPI_") + in.name;
    using Str0 = const char* (*)();
    using Str1 = const char* (*)(const char*);
    if (auto fn = reinterpret_cast<Str1>(native_symbol(symbol.c_str()))) {
        const char* text = fn(in.args_json.c_str());
        if (text == nullptr) {
            return fail("library_too_old", symbol + " returned nothing");
        }
        return ok_data(text);
    }
    if (auto fn = reinterpret_cast<Str0>(native_symbol(symbol.c_str()))) {
        const char* text = fn();
        return ok_data(text ? text : "{}");
    }
    return fail("library_not_loaded", "blazium_api is not loaded");
}

bool native_library_loaded() {
    return native_symbol("BlaziumAPI_InitFlat") != nullptr;
}

} // namespace

Result Client::connect_dispatch(const CallInput& in) {
    Result skip;
    skip.code = "unhandled";
#if defined(__EMSCRIPTEN__)
    (void)in;
    return skip;
#else
    const bool start = in.table == "games" && in.name == "start_login";
    const bool cancel = in.table == "games" && in.name == "cancel_login";
    const bool restore = in.table == "games" && (in.name == "restore_session" || in.name == "restore_session_from");
    const bool steam = in.table == "games" && in.name == "sign_in_with_steam_ticket";
    const bool logged = !connect_jwt_.empty();
    if (!start && !cancel && !restore && !steam && !logged) {
        return skip;
    }
    auto bearer = [&](const std::string& method, const std::string& url, const std::string& body) {
        HttpRequest request;
        request.method = method;
        request.url = url;
        request.body = body;
        request.authorization = "Bearer " + connect_jwt_;
        return send_(request);
    };
    if (start) {
        connect_game_uid_ = field(in.args_json, "game_uid");
        if (socket_) {
            std::string inbound;
            const bool opened = socket_("wss://login.blazium.online/api/v1/connect", std::string("blazium,") + connect_game_uid_, "{\"action\":\"getid\"}", inbound);
            if (opened) {
                const std::string jwt = field(inbound, "jwt");
                if (!jwt.empty()) {
                    connect_jwt_ = jwt;
                }
                return ok_data(inbound.empty() ? "{}" : inbound);
            }
        }
        HttpRequest create;
        create.method = "POST";
        create.url = "https://login.blazium.online/api/v1/session";
        create.body = std::string("{\"game_uid\":\"") + connect_game_uid_ + "\"}";
        const HttpResponse made = send_(create);
        if (made.status != 200) {
            return fail("NETWORK", made.body.empty() ? "the sign-in service could not be reached" : made.body, true);
        }
        connect_cid_ = field(made.body, "cid");
        connect_secret_ = field(made.body, "secret");
        HttpRequest poll;
        poll.method = "GET";
        poll.url = "https://login.blazium.online/api/v1/session/" + connect_cid_ + "?wait=1&seen=waiting";
        poll.authorization = "Bearer " + connect_secret_;
        const HttpResponse waited = send_(poll);
        const std::string jwt = field(waited.body, "jwt");
        if (!jwt.empty()) {
            connect_jwt_ = jwt;
        }
        return ok_data(waited.body.empty() ? made.body : waited.body);
    }
    if (cancel) {
        if (!connect_cid_.empty()) {
            HttpRequest drop;
            drop.method = "DELETE";
            drop.url = "https://login.blazium.online/api/v1/session/" + connect_cid_;
            drop.authorization = "Bearer " + connect_secret_;
            send_(drop);
        }
        connect_cid_.clear();
        connect_secret_.clear();
        return ok_data("{}");
    }
    if (restore) {
        const std::string token = field(in.args_json, "token");
        if (!token.empty()) {
            connect_jwt_ = token;
        }
        return ok_data(connect_jwt_.empty() ? "{}" : std::string("{\"jwt\":\"") + connect_jwt_ + "\"}");
    }
    if (in.table == "games" && in.name == "export_session") {
        return ok_data(std::string("{\"jwt\":\"") + connect_jwt_ + "\"}");
    }
    if (in.table == "games" && in.name == "logout") {
        bearer("POST", "https://api.blazium.online/api/v1/private/logout", "");
        connect_jwt_.clear();
        return ok_data("{}");
    }
    if (steam) {
        std::string game = field(in.args_json, "game_uid");
        if (game.empty()) {
            game = connect_game_uid_;
        }
        if (game.empty()) {
            return fail("BAD_REQUEST", "game_uid is required");
        }
        HttpRequest request;
        request.method = "POST";
        request.url = "https://api.blazium.online/api/v1/steam/" + game + "/auth";
        request.body = in.args_json;
        const HttpResponse response = send_(request);
        if (response.status < 200 || response.status >= 300) {
            return fail("request_failed", response.body.empty() ? "the steam ticket was refused" : response.body);
        }
        const std::string jwt = field(response.body, "jwt");
        if (!jwt.empty()) {
            connect_jwt_ = jwt;
        }
        return ok_data(response.body.empty() ? "{}" : response.body);
    }
    const std::string api = "https://api.blazium.online/api/v1";
    const std::string game = connect_game_uid_;
    std::string method = "POST";
    std::string url;
    std::string body = in.args_json;
    if (in.name == "request_chat_token") {
        url = api + "/private/irc/token";
        body = "{}";
    } else if (in.name == "ownership") {
        method = "GET";
        url = api + "/private/games/" + game + "/ownership";
        body.clear();
    } else if (in.name == "progress") {
        method = "GET";
        url = api + "/private/player/progress?game_id=" + game;
        body.clear();
    } else if (in.name == "unlock_achievement" || in.name == "set_stat" || in.name == "record_event" || in.name == "queue_event" || in.name == "flush_events" || in.name == "record_standard_events" || in.name == "record_standard_batch") {
        url = api + "/private/player/progress";
    } else if (in.name == "report_bug") {
        url = api + "/games/" + game + "/bugs";
    } else if (in.name == "bug_notices") {
        method = "GET";
        url = api + "/games/" + game + "/bugs/notices";
        body.clear();
    } else if (in.name == "ack_bug_notices") {
        url = api + "/games/" + game + "/bugs/notices/ack";
    } else if (in.name == "patch_notices") {
        method = "GET";
        url = api + "/games/" + game + "/patch/notices";
        body.clear();
    } else if (in.name == "ack_patch_notices") {
        url = api + "/games/" + game + "/patch/notices/ack";
    } else if (in.name == "transfer_item") {
        url = api + "/private/items/transfer";
    } else if (in.name == "request_scoped_token") {
        url = api + "/private/games/" + game + "/tokens";
    } else if (in.name == "refresh_session") {
        url = api + "/public/token/refresh";
        body = "{}";
    } else {
        return skip;
    }
    const HttpResponse response = bearer(method, url, body);
    if (in.name == "refresh_session") {
        const std::string next = field(response.body, "jwt");
        if (!next.empty()) {
            connect_jwt_ = next;
        }
    }
    if (response.status < 200 || response.status >= 300) {
        return fail("request_failed", response.body.empty() ? "the request was refused" : response.body);
    }
    return ok_data(response.body.empty() ? "{}" : response.body);
#endif
}

Result Client::call(const CallInput& in, Host* host) {
    const Spec* spec = find_spec(in.table, in.name);
    if (spec == nullptr) {
        return fail("BAD_REQUEST", "unknown method");
    }
    if (in.table == "service" && in.name == "call_service") {
        const std::string method = field(in.args_json, "method");
        if (blocked_namespace(method)) {
            return fail("NOT_SUPPORTED", method + " is not supported on the web");
        }
        if (!in.web || host == nullptr || !host->has_blazium()) {
            return fail("NO_HOST", "window.Blazium is not available");
        }
        if (method.empty()) {
            return fail("BAD_REQUEST", "method is required");
        }
        return host->godot_call(method, field(in.args_json, "params").empty() ? "{}" : field(in.args_json, "params"));
    }
    if (in.web) {
        if (spec->web == WebPolicy::Unsupported) {
            return fail("NOT_SUPPORTED", std::string(spec->name) + " is not available in the browser");
        }
        if (spec->web == WebPolicy::Call || spec->web == WebPolicy::Token) {
            if (host == nullptr || !host->has_blazium()) {
                return fail("NO_HOST", "window.Blazium is not available");
            }
        }
        if (spec->web == WebPolicy::Call) {
            const std::string method = spec->godot[0] ? spec->godot : field(in.args_json, "method");
            return host->godot_call(method, in.args_json);
        }
        if (spec->web == WebPolicy::Token) {
            std::string audience = field(in.args_json, "audience");
            if (audience.empty()) {
                audience = "lobby";
            }
            if (!allowed_audience(audience)) {
                return fail("bad_audience", "audience must be sapi or lobby");
            }
            const std::string url = token_url(in.origin, in.discord_app_id);
            if (url.empty()) {
                return fail("NO_HOST", "the play origin is not https");
            }
            Result posted = host->post_token(url, audience);
            if (posted.ok) {
                const std::string token = field(posted.data_json, "token");
                const std::string expires = field(posted.data_json, "expires_in");
                if (!token.empty()) {
                    int seconds = 600;
                    if (!expires.empty()) {
                        try {
                            seconds = std::stoi(expires);
                        } catch (...) {
                            seconds = 600;
                        }
                    }
                    tokens_.put(audience, token, seconds, in.now_ms);
                }
            }
            return posted;
        }
    } else if (spec->web == WebPolicy::Unsupported || spec->web == WebPolicy::Call || spec->web == WebPolicy::Token) {
        if (in.table == "sapi") {
            HttpRequest request;
            request.method = "POST";
            request.url = "https://sapi.blazium.online/v1/logic";
            request.body = in.args_json;
            request.idempotency_key = new_idempotency_key();
            HttpResponse response;
            for (int attempt = 0; attempt < 4; ++attempt) {
                request.attempt = attempt;
                response = send_(request);
                const SapiAttempt decision = sapi_attempt(response.status, attempt, 3);
                if (response.status >= 200 && response.status < 300) {
                    return ok_data(response.body.empty() ? "{}" : response.body);
                }
                if (!decision.retry) {
                    break;
                }
            }
            return fail("NETWORK", "the scripted api did not answer", true);
        }
        if (in.table == "lobby" && (in.name == "send_action" || in.name == "send_chat" || in.name == "set_ready" ||
                                    in.name == "kick" || in.name == "start_game" || in.name == "get_lobby_data")) {
            if (!native_library_loaded() && !connect_jwt_.empty()) {
                return connect_lobby(in);
            }
            const std::string frame = lobby_.send_op(in.name, in.args_json, in.now_ms);
            return ok_data(std::string("{\"frame\":") + "\"" + json_escape(frame) + "\"}");
        }
        if (!native_library_loaded()) {
            const Result connected = connect_dispatch(in);
            if (connected.code != "unhandled") {
                return connected;
            }
        }
        return call_native(in);
    }
    if (in.name == "forget_scoped_tokens" || in.name == "cancel_login") {
        tokens_.forget();
        if (in.name == "cancel_login" && !in.web && !native_library_loaded()) {
            const Result connected = connect_dispatch(in);
            if (connected.code != "unhandled") {
                return connected;
            }
        }
        return ok_data("{}");
    }
    if (in.name == "adopt_bridge_session") {
        ++epoch_;
        return ok_data(std::string("{\"epoch\":") + std::to_string(epoch_) + "}");
    }
    if (in.name == "device_uid") {
        if (device_uid_.empty()) {
            device_uid_ = new_idempotency_key();
        }
        return ok_data(std::string("{\"device_uid\":\"") + device_uid_ + "\"}");
    }
    if (in.name == "is_web_bridged") {
        return ok_data(in.web && host && host->has_blazium() ? "{\"bridged\":true}" : "{\"bridged\":false}");
    }
    if (in.name == "is_ready" || in.name == "is_initialized" || in.name == "poll") {
        return ok_data("{}");
    }
    if (in.name == "set_listener") {
        return ok_data("{}");
    }
    if (in.name == "handle_event") {
        const std::string event = field(in.args_json, "event");
        if (!known_event(event)) {
            return fail("BAD_REQUEST", "unknown event");
        }
        emit(event, field(in.args_json, "data").empty() ? "{}" : field(in.args_json, "data"));
        return ok_data("{}");
    }
    if (in.name == "parse_launch_context") {
        return ok_data("{\"type\":\"none\",\"params\":{}}");
    }
    if (in.name == "signal_url") {
        return ok_data("{\"url\":\"wss://turn.blazium.online/v1/signal\"}");
    }
    return ok_data("{}");
}

} // namespace blazium

// Copyright 2020-2026 The Defold Foundation
// Copyright 2014-2020 King
// Copyright 2009-2014 Ragnar Svensson, Christian Murray
// Licensed under the Defold License version 1.0 (the "License"); you may not use
// this file except in compliance with the License.
//
// You may obtain a copy of the License, together with FAQs at
// https://www.defold.com/license

#include "blazium_api.hpp"
#include "blazium_jpeg.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <mutex>
#include <random>
#include <set>
#include <sstream>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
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
    {"games", "bug_report_result", WebPolicy::Local, ""},
    {"games", "save_bug_report", WebPolicy::Local, ""},
    {"games", "saved_bug_reports", WebPolicy::Local, ""},
    {"games", "clear_saved_bug_reports", WebPolicy::Local, ""},
    {"games", "take_bug_picture", WebPolicy::Local, ""},
    {"games", "bug_picture", WebPolicy::Local, ""},
    {"games", "drop_bug_picture", WebPolicy::Local, ""},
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
    {"games", "record_event", WebPolicy::Call, "analytics.track"},
    {"games", "queue_event", WebPolicy::Call, "analytics.track"},
    {"games", "flush_events", WebPolicy::Call, "analytics.flush"},
    {"games", "device_uid", WebPolicy::Local, ""},
    {"games", "record_standard_events", WebPolicy::Call, "analytics.track"},
    {"games", "record_standard_batch", WebPolicy::Call, "analytics.track"},
    {"games", "boot_ok", WebPolicy::Call, "analytics.track"},
    {"games", "first_input", WebPolicy::Call, "analytics.track"},
    {"games", "quit", WebPolicy::Call, "analytics.track"},
    {"games", "configure_analytics", WebPolicy::Call, "analytics.configure"},
    {"games", "track", WebPolicy::Call, "analytics.track"},
    {"games", "level_start", WebPolicy::Call, "analytics.levelStart"},
    {"games", "level_complete", WebPolicy::Call, "analytics.levelComplete"},
    {"games", "level_fail", WebPolicy::Call, "analytics.levelFail"},
    {"games", "currency_earned", WebPolicy::Call, "analytics.currencyEarned"},
    {"games", "currency_spent", WebPolicy::Call, "analytics.currencySpent"},
    {"games", "item_acquired", WebPolicy::Call, "analytics.itemAcquired"},
    {"games", "item_used", WebPolicy::Call, "analytics.itemUsed"},
    {"games", "match_start", WebPolicy::Call, "analytics.matchStart"},
    {"games", "match_end", WebPolicy::Call, "analytics.matchEnd"},
    {"games", "tutorial_step", WebPolicy::Call, "analytics.tutorialStep"},
    {"games", "ui_action", WebPolicy::Call, "analytics.uiAction"},
    {"games", "purchase", WebPolicy::Call, "analytics.purchase"},
    {"games", "ad_event", WebPolicy::Call, "analytics.adEvent"},
    {"games", "error_event", WebPolicy::Call, "analytics.errorEvent"},
    {"games", "screen", WebPolicy::Call, "analytics.screen"},
    {"games", "set_global_fields", WebPolicy::Call, "analytics.setGlobalFields"},
    {"games", "set_player_group", WebPolicy::Call, "analytics.setPlayerGroup"},
    {"games", "start_session", WebPolicy::Call, "analytics.startSession"},
    {"games", "end_session", WebPolicy::Call, "analytics.endSession"},
    {"games", "set_consent", WebPolicy::Call, "analytics.setConsent"},
    {"games", "flush", WebPolicy::Call, "analytics.flush"},
    {"games", "reset_install_id", WebPolicy::Call, "analytics.resetInstallId"},
    {"games", "delete_my_data", WebPolicy::Call, "analytics.deleteMyData"},
    {"games", "analytics_state", WebPolicy::Call, "analytics.getState"},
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
    {"sapi", "result", WebPolicy::Local, ""},
    {"games", "result", WebPolicy::Local, ""},
    {"lobby", "result", WebPolicy::Local, ""},
    {"ice", "result", WebPolicy::Local, ""},
    {"service", "result", WebPolicy::Local, ""},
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
    "lobby.message",
    "lobby.chat_rejected",
    "lobby.closed",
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
    "games.report_bug", "games.bug_report_result", "games.save_bug_report", "games.saved_bug_reports",
    "games.clear_saved_bug_reports", "games.take_bug_picture", "games.bug_picture", "games.drop_bug_picture", "games.bug_notices", "games.ack_bug_notices", "games.ownership", "games.progress",
    "games.set_presence", "games.patch_notices", "games.ack_patch_notices", "games.transfer_item",
    "games.socket_item", "games.unsocket_item", "games.set_item_stats", "games.use_item",
    "games.unlock_achievement", "games.set_stat", "games.record_event", "games.queue_event",
    "games.flush_events", "games.device_uid", "games.record_standard_events", "games.record_standard_batch",
    "games.boot_ok", "games.first_input", "games.quit",
    "games.configure_analytics", "games.track", "games.level_start", "games.level_complete", "games.level_fail",
    "games.currency_earned", "games.currency_spent", "games.item_acquired", "games.item_used",
    "games.match_start", "games.match_end", "games.tutorial_step", "games.ui_action",
    "games.purchase", "games.ad_event", "games.error_event", "games.screen",
    "games.set_global_fields", "games.set_player_group", "games.start_session", "games.end_session",
    "games.set_consent", "games.flush", "games.reset_install_id", "games.delete_my_data", "games.analytics_state",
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
    "sapi.invoke", "sapi.call_logic", "sapi.get_public_config", "sapi.result",
    "games.result", "lobby.result", "ice.result", "service.result",
    "service.is_web_bridged", "service.is_initialized", "service.server_now", "service.prompt_sign_in",
    "service.gameplay_start", "service.gameplay_stop", "service.game_ready", "service.call_service",
    "service.lobby_token", "service.ice_servers", "service.handle_event", "service.parse_launch_context",
    "blazium.set_listener",
};

constexpr size_t kMaxEventBytes = 4096;
constexpr size_t kMaxBatchEvents = 100;
constexpr size_t kMaxRequestBytes = 256 * 1024;
constexpr size_t kMaxGlobalFields = 3;
constexpr int kPlaySessionText = 2; // the first consent text that names play sessions
constexpr int64_t kAliveMs = 60000;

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
    for (unsigned char c : value) {
        switch (c) {
        case '\\': out += "\\\\"; break;
        case '"': out += "\\\""; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        case '\0': break; // Strip NUL bytes (PostgreSQL jsonb rejects NUL).
        default:
            if (c < 0x20) {
                char buf[8];
                std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned int>(c));
                out += buf;
            } else {
                out += static_cast<char>(c);
            }
            break;
        }
    }
    return out;
}

std::string json_quote(const std::string& value) {
    return std::string("\"") + json_escape(value) + "\"";
}

bool is_hex32(const std::string& value) {
    if (value.size() != 32) {
        return false;
    }
    for (char c : value) {
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) {
            return false;
        }
    }
    return true;
}

std::string trim(const std::string& s) {
    const auto first = s.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) {
        return "";
    }
    const auto last = s.find_last_not_of(" \t\r\n");
    return s.substr(first, last - first + 1);
}

std::string to_lower(std::string s) {
    for (char& c : s) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

std::string to_upper(std::string s) {
    for (char& c : s) {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    return s;
}

int64_t current_unix_ms(int64_t provided_ms) {
    if (provided_ms > 0) {
        return provided_ms;
    }
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::system_clock::now().time_since_epoch())
        .count();
}

const char* current_platform() {
#if defined(__EMSCRIPTEN__)
    return "web";
#elif defined(_WIN32)
    return "windows";
#elif defined(__APPLE__)
    return "macos";
#elif defined(__ANDROID__)
    return "android";
#else
    return "linux";
#endif
}

// Parse top-level key -> raw JSON value pairs from a JSON object string.
std::vector<std::pair<std::string, std::string>> parse_top_level_object(const std::string& json) {
    std::vector<std::pair<std::string, std::string>> pairs;
    size_t i = 0;
    const size_t n = json.size();
    auto skip_ws = [&]() {
        while (i < n && (json[i] == ' ' || json[i] == '\t' || json[i] == '\r' || json[i] == '\n')) {
            ++i;
        }
    };
    auto parse_string = [&]() -> std::string {
        if (i >= n || json[i] != '"') {
            return "";
        }
        ++i;
        std::string out;
        while (i < n) {
            char c = json[i++];
            if (c == '\\' && i < n) {
                char e = json[i++];
                switch (e) {
                case '"': out += '"'; break;
                case '\\': out += '\\'; break;
                case '/': out += '/'; break;
                case 'n': out += '\n'; break;
                case 'r': out += '\r'; break;
                case 't': out += '\t'; break;
                default: out += e; break;
                }
                continue;
            }
            if (c == '"') {
                break;
            }
            out += c;
        }
        return out;
    };
    skip_ws();
    if (i >= n || json[i] != '{') {
        return pairs;
    }
    ++i;
    while (i < n) {
        skip_ws();
        if (i >= n || json[i] == '}') {
            break;
        }
        if (json[i] == ',') {
            ++i;
            continue;
        }
        if (json[i] != '"') {
            break;
        }
        std::string key = parse_string();
        skip_ws();
        if (i >= n || json[i] != ':') {
            break;
        }
        ++i;
        skip_ws();
        if (i >= n) {
            break;
        }
        const size_t start = i;
        if (json[i] == '"') {
            ++i;
            while (i < n) {
                if (json[i] == '\\' && i + 1 < n) {
                    i += 2;
                    continue;
                }
                if (json[i] == '"') {
                    ++i;
                    break;
                }
                ++i;
            }
        } else if (json[i] == '{' || json[i] == '[') {
            int depth = 0;
            bool in_str = false;
            while (i < n) {
                char c = json[i++];
                if (in_str) {
                    if (c == '\\' && i < n) {
                        ++i;
                    } else if (c == '"') {
                        in_str = false;
                    }
                    continue;
                }
                if (c == '"') {
                    in_str = true;
                } else if (c == '{' || c == '[') {
                    ++depth;
                } else if (c == '}' || c == ']') {
                    --depth;
                    if (depth == 0) {
                        break;
                    }
                }
            }
        } else {
            while (i < n && json[i] != ',' && json[i] != '}' && json[i] != ' ' && json[i] != '\t' && json[i] != '\r' && json[i] != '\n') {
                ++i;
            }
        }
        std::string raw_val = trim(json.substr(start, i - start));
        if (!key.empty() && !raw_val.empty()) {
            pairs.emplace_back(std::move(key), std::move(raw_val));
        }
    }
    return pairs;
}

bool json_raw_is_string(const std::string& raw) {
    return raw.size() >= 2 && raw.front() == '"' && raw.back() == '"';
}

std::string unquote_json_string(const std::string& raw) {
    if (!json_raw_is_string(raw)) {
        return raw;
    }
    std::string out;
    for (size_t i = 1; i + 1 < raw.size(); ++i) {
        if (raw[i] == '\\' && i + 2 < raw.size()) {
            char e = raw[++i];
            switch (e) {
            case '"': out += '"'; break;
            case '\\': out += '\\'; break;
            case '/': out += '/'; break;
            case 'n': out += '\n'; break;
            case 'r': out += '\r'; break;
            case 't': out += '\t'; break;
            default: out += e; break;
            }
            continue;
        }
        out += raw[i];
    }
    return out;
}

bool find_raw_field(const std::vector<std::pair<std::string, std::string>>& pairs, const std::string& key, std::string& out) {
    for (const auto& kv : pairs) {
        if (kv.first == key) {
            out = kv.second;
            return true;
        }
    }
    return false;
}

std::string find_string_field(const std::vector<std::pair<std::string, std::string>>& pairs, const std::string& key) {
    std::string raw;
    if (!find_raw_field(pairs, key, raw) || raw == "null") {
        return "";
    }
    return unquote_json_string(raw);
}

bool find_bool_field(const std::vector<std::pair<std::string, std::string>>& pairs, const std::string& key, bool& out) {
    std::string raw;
    if (!find_raw_field(pairs, key, raw)) {
        return false;
    }
    if (raw == "true") {
        out = true;
        return true;
    }
    if (raw == "false") {
        out = false;
        return true;
    }
    return false;
}

bool find_double_field(const std::vector<std::pair<std::string, std::string>>& pairs, const std::string& key, double& out) {
    std::string raw;
    if (!find_raw_field(pairs, key, raw) || raw == "null" || json_raw_is_string(raw)) {
        return false;
    }
    char* end = nullptr;
    const double v = std::strtod(raw.c_str(), &end);
    if (end == raw.c_str() || !std::isfinite(v)) {
        return false;
    }
    out = v;
    return true;
}

bool find_int64_field(const std::vector<std::pair<std::string, std::string>>& pairs, const std::string& key, int64_t& out) {
    double v = 0;
    if (!find_double_field(pairs, key, v)) {
        return false;
    }
    out = static_cast<int64_t>(std::llround(v));
    return true;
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

bool is_launch_event(const std::string& name) {
    return name == "session_start" || name == "session_end" || name == "boot_ok" ||
           name == "first_input" || name == "quit" || name == "crash";
}

int event_priority(const std::string& name) {
    if (name == "session_start" || name == "session_end" || name == "boot_ok" ||
        name == "first_input" || name == "quit" || name == "purchase") {
        return 3;
    }
    if (name == "level_start" || name == "level_complete" || name == "level_fail" ||
        name == "currency_earned" || name == "currency_spent" ||
        name == "item_acquired" || name == "item_used" ||
        name == "match_start" || name == "match_end" ||
        name == "tutorial_step" || name == "ad_event" || name == "error_event") {
        return 2;
    }
    return 1;
}

bool is_standard_launch_milestone(const std::string& name) {
    return name == "session_start" || name == "boot_ok" || name == "first_input" ||
           name == "session_end" || name == "quit";
}

bool is_analytics_method(const std::string& table, const std::string& name) {
    if (table != "games") {
        return false;
    }
    return name == "configure_analytics" || name == "record_event" || name == "queue_event" ||
           name == "record_standard_events" || name == "record_standard_batch" ||
           name == "boot_ok" || name == "first_input" || name == "quit" ||
           name == "flush_events" || name == "flush" || name == "track" ||
           name == "level_start" || name == "level_complete" || name == "level_fail" ||
           name == "currency_earned" || name == "currency_spent" ||
           name == "item_acquired" || name == "item_used" || name == "match_start" || name == "match_end" ||
           name == "tutorial_step" || name == "ui_action" || name == "purchase" || name == "ad_event" ||
           name == "error_event" || name == "screen" || name == "set_global_fields" ||
           name == "set_player_group" || name == "start_session" || name == "end_session" ||
           name == "set_consent" || name == "reset_install_id" || name == "delete_my_data" ||
           name == "analytics_state" || name == "device_uid";
}

std::string unescape_json_string(const std::string& raw) {
    std::string out;
    out.reserve(raw.size());
    for (size_t i = 0; i < raw.size(); ++i) {
        if (raw[i] == '\\' && i + 1 < raw.size()) {
            char e = raw[++i];
            switch (e) {
            case '"': out += '"'; break;
            case '\\': out += '\\'; break;
            case '/': out += '/'; break;
            case 'n': out += '\n'; break;
            case 'r': out += '\r'; break;
            case 't': out += '\t'; break;
            default: out += e; break;
            }
            continue;
        }
        out += raw[i];
    }
    return out;
}

std::vector<std::string> split_json_array_items(const std::string& json_arr) {
    std::vector<std::string> items;
    const size_t open = json_arr.find('[');
    if (open == std::string::npos) {
        return items;
    }
    size_t i = open + 1;
    while (i < json_arr.size()) {
        while (i < json_arr.size() && (json_arr[i] == ' ' || json_arr[i] == '\t' || json_arr[i] == '\r' ||
                                       json_arr[i] == '\n' || json_arr[i] == ',')) {
            ++i;
        }
        if (i >= json_arr.size() || json_arr[i] == ']') {
            break;
        }
        const size_t start = i;
        int depth = 0;
        bool in_str = false;
        while (i < json_arr.size()) {
            const char c = json_arr[i];
            if (in_str) {
                if (c == '\\' && i + 1 < json_arr.size()) {
                    i += 2;
                    continue;
                }
                if (c == '"') {
                    in_str = false;
                }
                ++i;
                continue;
            }
            if (c == '"') {
                in_str = true;
            } else if (c == '{' || c == '[') {
                ++depth;
            } else if (c == '}' || c == ']') {
                if (depth == 0) {
                    break;
                }
                --depth;
            } else if (c == ',' && depth == 0) {
                break;
            }
            ++i;
        }
        const std::string item = trim(json_arr.substr(start, i - start));
        if (!item.empty()) {
            items.push_back(item);
        }
    }
    return items;
}

// The rows of a list in the service's answer, such as "rejected" or "results".
std::vector<std::vector<std::pair<std::string, std::string>>> answer_rows(const std::string& body, const std::string& list) {
    std::vector<std::vector<std::pair<std::string, std::string>>> rows;
    const auto pairs = parse_top_level_object(body);
    std::string raw;
    if (!find_raw_field(pairs, list, raw)) {
        std::string data;
        if (!find_raw_field(pairs, "data", data) || !find_raw_field(parse_top_level_object(data), list, raw)) {
            return rows;
        }
    }
    for (const auto& item : split_json_array_items(raw)) {
        if (item[0] == '{') {
            rows.push_back(parse_top_level_object(item));
        }
    }
    return rows;
}

std::string service_message(const std::string& body) {
    std::string error;
    find_raw_field(parse_top_level_object(body), "error", error);
    return !error.empty() && error[0] == '{' ? find_string_field(parse_top_level_object(error), "message") : unquote_json_string(error);
}

// 4033: the project takes no reports, for example because its owner paused them.
bool reporting_is_off(const HttpResponse& resp) {
    std::string error;
    int64_t code = 0;
    return resp.status == 403 && find_raw_field(parse_top_level_object(resp.body), "error", error) &&
           find_int64_field(parse_top_level_object(error), "code", code) && code == 4033;
}

} // namespace

std::string Result::json() const {
    if (ok) {
        return std::string("{\"ok\":true,\"data\":") + data_json + "}";
    }
    return std::string("{\"ok\":false,\"error\":{\"code\":\"") + json_escape(code) + "\",\"message\":\"" +
           json_escape(message) + "\",\"retryable\":" + (retryable ? "true" : "false") +
           (key.empty() ? "" : ",\"key\":" + json_quote(key)) + (status == 0 ? "" : ",\"status\":" + std::to_string(status)) + "}}";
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

std::string token_url(const std::string& origin) {
    // Use only the current play page. Lua arguments cannot choose the host.
    if (origin.rfind("https://", 0) != 0) {
        return "";
    }
    const auto dot = origin.find('.', 8);
    if (dot == std::string::npos || dot == 8) {
        return "";
    }
    const std::string label = origin.substr(8, dot - 8);
    const std::string domain = origin.substr(dot);
    if (domain == ".play.blazium.online" && label.size() <= 63 && label.front() != '-' && label.back() != '-' &&
        label.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-") == std::string::npos) {
        return origin + "/blazium/token";
    }
    if (domain == ".discordsays.com" && label.size() >= 17 && label.size() <= 20 &&
        label.find_first_not_of("0123456789") == std::string::npos) {
        return origin + "/.proxy/blazium/token";
    }
    return "";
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

SapiAttempt sapi_attempt(int status, int attempt, int max_retries, int original_status) {
    SapiAttempt out;
    const bool retryable = status == 429 || status == 503 || (status == 504 && original_status == 503) || status == 0;
    out.retry = retryable && attempt < max_retries;
    out.send = attempt == 0 || out.retry;
    out.delay_ms = out.retry ? (500 * (1 << attempt)) : 0; // as in our other SDKs
    if (attempt > 0 && !retryable) {
        out.send = false;
    }
    return out;
}

std::string new_random_hex32() {
    uint32_t words[4] = {};
#if defined(__cpp_exceptions) || defined(_CPPUNWIND)
    try {
#endif
        std::random_device rd;
        for (int i = 0; i < 4; ++i) {
            words[i] = rd();
        }
#if defined(__cpp_exceptions) || defined(_CPPUNWIND)
    } catch (...) {
        static std::atomic<uint64_t> counter{1};
        const uint64_t t = static_cast<uint64_t>(std::chrono::high_resolution_clock::now().time_since_epoch().count());
        const uint64_t c = counter.fetch_add(1);
        std::mt19937_64 gen(t ^ (c * 0x9e3779b97f4a7c15ULL));
        const uint64_t a = gen();
        const uint64_t b = gen();
        words[0] = static_cast<uint32_t>(a >> 32);
        words[1] = static_cast<uint32_t>(a & 0xffffffffu);
        words[2] = static_cast<uint32_t>(b >> 32);
        words[3] = static_cast<uint32_t>(b & 0xffffffffu);
    }
#endif
    char buf[33];
    std::snprintf(buf, sizeof(buf), "%08x%08x%08x%08x", words[0], words[1], words[2], words[3]);
    return std::string(buf, 32);
}

std::string new_idempotency_key() {
    return new_random_hex32();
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
    : send_(std::move(send)), can_wait_(static_cast<bool>(send_)), lobby_([](const std::string&) {}) {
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

namespace {
void native_user_dir(const std::string& dir);
}

void Client::set_storage_dir(const std::string& dir) {
    if (storage_dir_ == dir) {
        return;
    }
    storage_dir_ = dir;
    if (native_ready_) {
        native_user_dir(resolved_storage_dir());
    }
    analytics_loaded_ = false;
    install_id_.clear();
    device_uid_.clear();
    queue_.clear();
    consent_ = ConsentState::Unknown;
    level_attempts_.clear();
    total_playtime_seconds_ = 0;
    session_count_ = 0;
    consent_text_ = 0;
    session_agreed_ = false;
    session_stored_ = false;
    killed_run_ = SavedSession();
}

std::string Client::resolved_storage_dir() const {
    if (!storage_dir_.empty()) {
        return storage_dir_;
    }
    if (const char* env_dir = std::getenv("BLAZIUM_STORAGE_DIR")) {
        if (env_dir[0] != '\0') {
            return std::string(env_dir);
        }
    }
#ifdef _WIN32
    if (const char* local = std::getenv("LOCALAPPDATA")) {
        if (local[0] != '\0') {
            return std::string(local) + "\\blazium_games";
        }
    }
    if (const char* tmp = std::getenv("TEMP")) {
        if (tmp[0] != '\0') {
            return std::string(tmp) + "\\blazium_games";
        }
    }
    return ".blazium_games";
#else
    if (const char* xdg = std::getenv("XDG_DATA_HOME")) {
        if (xdg[0] != '\0') {
            return std::string(xdg) + "/blazium_games";
        }
    }
    if (const char* home = std::getenv("HOME")) {
        if (home[0] != '\0') {
            return std::string(home) + "/.local/share/blazium_games";
        }
    }
    return "/tmp/blazium_games";
#endif
}

void Client::new_session_id() {
    do {
        session_id_ = new_random_hex32();
    } while (!install_id_.empty() && session_id_ == install_id_);
}

std::string Client::ensure_session_id() {
    if (!is_hex32(session_id_)) {
        new_session_id();
    }
    return session_id_;
}

bool Client::consent_allows_tracking() const {
    if (consent_ == ConsentState::Denied) {
        return false;
    }
    if (require_consent_ && consent_ != ConsentState::Granted) {
        return false;
    }
    return true;
}

bool Client::can_use_install_id() const {
    return consent_ == ConsentState::Granted && is_hex32(install_id_);
}

void Client::load_state_from_disk() {
    const std::string dir = resolved_storage_dir();
    if (dir.empty()) {
        return;
    }
    const std::filesystem::path path = std::filesystem::path(dir) / "analytics_state.json";
    std::ifstream in(path, std::ios::binary);
    if (!in.is_open()) {
        return;
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    const std::string content = ss.str();
    const auto pairs = parse_top_level_object(content);
    const std::string saved_consent = find_string_field(pairs, "consent");
    if (saved_consent == "granted") {
        consent_ = ConsentState::Granted;
    } else if (saved_consent == "denied") {
        consent_ = ConsentState::Denied;
    }
    const std::string saved_id = find_string_field(pairs, "install_id");
    if (consent_ == ConsentState::Granted && is_hex32(saved_id)) {
        install_id_ = saved_id;
        device_uid_ = saved_id;
    }
    int64_t val = 0;
    if (consent_ == ConsentState::Granted && find_int64_field(pairs, "consent_text", val) && val > 0 && val < 1000) {
        consent_text_ = static_cast<int>(val);
    }
    std::string session_raw;
    if (find_raw_field(pairs, "session", session_raw)) {
        const auto saved = parse_top_level_object(session_raw);
        killed_run_.id = find_string_field(saved, "id");
        killed_run_.build_id = find_string_field(saved, "build_id");
        find_int64_field(saved, "started", killed_run_.started_sec);
        find_int64_field(saved, "seen", killed_run_.seen_sec);
        find_bool_field(saved, "agreed", killed_run_.agreed);
    }
    if (find_int64_field(pairs, "total_playtime_seconds", val) && val >= 0) {
        total_playtime_seconds_ = val;
    }
    if (find_int64_field(pairs, "session_count", val) && val >= 0) {
        session_count_ = val;
    }
    std::string attempts_raw;
    if (find_raw_field(pairs, "attempts", attempts_raw)) {
        for (const auto& kv : parse_top_level_object(attempts_raw)) {
            char* end = nullptr;
            const long long cnt = std::strtoll(kv.second.c_str(), &end, 10);
            if (end != kv.second.c_str() && cnt >= 0) {
                level_attempts_[kv.first] = static_cast<int64_t>(cnt);
            }
        }
    }
}

void Client::save_state_to_disk() const {
    const std::string dir = resolved_storage_dir();
    if (dir.empty()) {
        return;
    }
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    if (ec) {
        return;
    }
    const std::filesystem::path target = std::filesystem::path(dir) / "analytics_state.json";
    const std::filesystem::path temp = std::filesystem::path(dir) / "analytics_state.json.tmp";
    std::ostringstream ss;
    const char* consent_str = consent_ == ConsentState::Granted ? "granted" : (consent_ == ConsentState::Denied ? "denied" : "unknown");
    ss << "{\"consent\":" << json_quote(consent_str);
    if (consent_ == ConsentState::Granted && is_hex32(install_id_)) {
        ss << ",\"install_id\":" << json_quote(install_id_);
    }
    if (consent_ == ConsentState::Granted && consent_text_ > 0) {
        ss << ",\"consent_text\":" << consent_text_;
    }
    if (session_active_ && session_stored_) {
        ss << ",\"session\":{\"id\":" << json_quote(session_id_)
           << ",\"build_id\":" << json_quote(build_id_)
           << ",\"started\":" << session_started_sec_
           << ",\"seen\":" << std::max(session_started_sec_, session_seen_sec_)
           << ",\"agreed\":" << (session_agreed_ ? "true" : "false") << "}";
    }
    ss << ",\"total_playtime_seconds\":" << total_playtime_seconds_;
    ss << ",\"session_count\":" << session_count_;
    ss << ",\"attempts\":{";
    bool first = true;
    for (const auto& kv : level_attempts_) {
        if (!first) {
            ss << ",";
        }
        first = false;
        ss << json_quote(kv.first) << ":" << kv.second;
    }
    ss << "}}";
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        if (!out.is_open()) {
            return;
        }
        out << ss.str();
        out.flush();
    }
    std::filesystem::rename(temp, target, ec);
    if (ec) {
        // On Windows rename can fail if target exists; remove then rename.
        std::error_code rm_ec;
        std::filesystem::remove(target, rm_ec);
        ec.clear();
        std::filesystem::rename(temp, target, ec);
    }
}

void Client::load_queue_from_disk(int64_t now_sec) {
    const std::string dir = resolved_storage_dir();
    if (dir.empty()) {
        return;
    }
    const std::filesystem::path path = std::filesystem::path(dir) / "analytics_queue.jsonl";
    std::ifstream in(path, std::ios::binary);
    if (!in.is_open()) {
        return;
    }
    std::set<std::string> seen;
    for (const auto& item : queue_) {
        seen.insert(item.event_id);
    }
    std::string line;
    std::vector<QueuedEvent> loaded;
    while (std::getline(in, line)) {
        line = trim(line);
        if (line.empty()) {
            continue;
        }
        const auto pairs = parse_top_level_object(line);
        const std::string eid = find_string_field(pairs, "event_id");
        const std::string ev_name = find_string_field(pairs, "event");
        std::string payload;
        if (eid.empty() || seen.count(eid) || !find_raw_field(pairs, "payload", payload) || payload.empty()) {
            continue;
        }
        int64_t qat = now_sec;
        find_int64_field(pairs, "queued_at", qat);
        int64_t prio = event_priority(ev_name);
        find_int64_field(pairs, "priority", prio);
        QueuedEvent ev;
        ev.event_id = eid;
        ev.event_name = ev_name;
        ev.queued_at_sec = qat;
        ev.priority = static_cast<int>(prio);
        find_bool_field(pairs, "agreed", ev.agreed);
        ev.payload_json = payload;
        seen.insert(eid);
        loaded.push_back(std::move(ev));
    }
    if (!loaded.empty()) {
        loaded.insert(loaded.end(), queue_.begin(), queue_.end());
        queue_ = std::move(loaded);
        prune_and_cap_queue(now_sec);
    }
}

void Client::save_queue_to_disk() const {
    const std::string dir = resolved_storage_dir();
    if (dir.empty()) {
        return;
    }
    std::error_code ec;
    const std::filesystem::path target = std::filesystem::path(dir) / "analytics_queue.jsonl";
    if (queue_.empty()) {
        std::filesystem::remove(target, ec);
        return;
    }
    std::filesystem::create_directories(dir, ec);
    if (ec) {
        return;
    }
    const std::filesystem::path temp = std::filesystem::path(dir) / "analytics_queue.jsonl.tmp";
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        if (!out.is_open()) {
            return;
        }
        for (const auto& ev : queue_) {
            out << "{\"event_id\":" << json_quote(ev.event_id)
                << ",\"event\":" << json_quote(ev.event_name)
                << ",\"queued_at\":" << ev.queued_at_sec
                << ",\"priority\":" << ev.priority
                << (ev.agreed ? ",\"agreed\":true" : "")
                << ",\"payload\":" << ev.payload_json << "}\n";
        }
        out.flush();
    }
    std::filesystem::rename(temp, target, ec);
    if (ec) {
        std::error_code rm_ec;
        std::filesystem::remove(target, rm_ec);
        ec.clear();
        std::filesystem::rename(temp, target, ec);
    }
}

void Client::prune_and_cap_queue(int64_t now_sec) {
    const int64_t cutoff = now_sec - max_queue_age_sec_;
    std::vector<QueuedEvent> kept;
    kept.reserve(queue_.size());
    size_t total_bytes = 0;
    for (auto& ev : queue_) {
        if (ev.queued_at_sec < cutoff) {
            continue;
        }
        total_bytes += ev.payload_json.size();
        kept.push_back(std::move(ev));
    }
    queue_ = std::move(kept);
    while (queue_.size() > max_queue_events_ || total_bytes > max_queue_bytes_) {
        size_t drop_idx = queue_.size();
        for (int prio = 1; prio <= 3 && drop_idx == queue_.size(); ++prio) {
            for (size_t i = 0; i < queue_.size(); ++i) {
                if (queue_[i].priority == prio) {
                    drop_idx = i;
                    break;
                }
            }
        }
        if (drop_idx == queue_.size()) {
            drop_idx = 0;
        }
        total_bytes = total_bytes > queue_[drop_idx].payload_json.size()
                          ? total_bytes - queue_[drop_idx].payload_json.size()
                          : 0;
        queue_.erase(queue_.begin() + static_cast<std::ptrdiff_t>(drop_idx));
    }
}

void Client::ensure_analytics_loaded(int64_t now_sec) {
    if (analytics_loaded_) {
        return;
    }
    analytics_loaded_ = true;
    load_state_from_disk();
    if (consent_ == ConsentState::Denied) {
        queue_.clear();
        save_queue_to_disk();
        return;
    }
    load_queue_from_disk(now_sec);
    close_killed_run(now_sec);
}

bool Client::play_sessions_agreed() const {
    return can_use_install_id() && consent_text_ >= kPlaySessionText;
}

int64_t Client::session_seconds(int64_t now_sec) const {
    return session_started_sec_ > 0 ? std::max<int64_t>(0, std::min<int64_t>(86400, now_sec - session_started_sec_)) : 0;
}

Result Client::begin_session(int64_t now_sec) {
    session_active_ = true;
    session_ended_ = false;
    session_agreed_ = play_sessions_agreed();
    session_started_sec_ = now_sec;
    session_seen_sec_ = now_sec;
    next_alive_ms_ = now_sec * 1000 + kAliveMs;
    ++session_count_;
    const Result started = enqueue_analytics_event("session_start", {}, "", now_sec);
    session_stored_ = started.ok && consent_allows_tracking() && !reporting_off_;
    save_state_to_disk();
    return started;
}

Result Client::finish_session(int64_t seconds, int64_t now_sec) {
    total_playtime_seconds_ += seconds;
    session_active_ = false;
    session_stored_ = false;
    session_ended_ = true;
    save_state_to_disk();
    return enqueue_analytics_event("session_end", {{"seconds", std::to_string(seconds)}}, "", now_sec);
}

// The game sends the end itself.
void Client::forget_session() {
    if (session_active_) {
        session_active_ = false;
        session_stored_ = false;
        session_ended_ = true;
        save_state_to_disk();
    }
}

// The last run of the game was killed or lost power, so it could not end its session itself.
void Client::close_killed_run(int64_t now_sec) {
    const SavedSession run = std::move(killed_run_);
    killed_run_ = SavedSession();
    if (!is_hex32(run.id) || run.started_sec <= 0) {
        return;
    }
    const int64_t seen = std::min(now_sec, std::max(run.started_sec, run.seen_sec));
    const int64_t seconds = std::max<int64_t>(0, std::min<int64_t>(86400, seen - run.started_sec));
    total_playtime_seconds_ += seconds;
    save_state_to_disk();
    // Events carry the build that sends them. After an update that would name the wrong one.
    if (!consent_allows_tracking() || run.build_id != build_id_ || seen < now_sec - max_queue_age_sec_) {
        return;
    }
    const bool agreed = session_agreed_;
    session_agreed_ = run.agreed && play_sessions_agreed();
    enqueue_analytics_event("session_end", {{"seconds", std::to_string(seconds)}, {"ending", json_quote("recovered")}}, "", now_sec, run.id, seen);
    session_agreed_ = agreed;
}

void Client::close(int64_t now_ms) {
    drop_lobby(Result());
    events_.clear();
    sapi_calls_.clear();
    if (!analytics_loaded_ || !session_active_) {
        return;
    }
    const int64_t now_sec = current_unix_ms(now_ms) / 1000;
    closing_ = true; // the event waits on the disk for the next start
    finish_session(session_seconds(now_sec), now_sec);
    closing_ = false;
}

Result Client::enqueue_analytics_event(const std::string& event_name,
                                       const std::vector<std::pair<std::string, std::string>>& typed_fields,
                                       const std::string& extra_object_json,
                                       int64_t now_sec,
                                       const std::string& override_session_id,
                                       int64_t override_client_time) {
    ensure_analytics_loaded(now_sec);
    if (!consent_allows_tracking()) {
        const char* reason = consent_ == ConsentState::Denied ? "consent_denied" : "consent_pending";
        return ok_data(std::string("{\"queued\":false,\"reason\":") + json_quote(reason) + "}");
    }
    if (reporting_off_) {
        return ok_data("{\"queued\":false,\"reason\":\"reporting_off\"}");
    }
    const std::string sid = is_hex32(override_session_id) ? override_session_id : ensure_session_id();
    const bool has_id = can_use_install_id();
    std::string eid;
    do {
        eid = new_random_hex32();
    } while (eid == sid || (has_id && eid == install_id_));

    const int64_t client_time = override_client_time > 0 ? override_client_time : now_sec;
    std::vector<std::pair<std::string, std::string>> fields;
    std::set<std::string> seen;
    auto add_raw = [&](const std::string& k, const std::string& raw_val) {
        if (k.empty() || raw_val.empty() || raw_val == "null" || seen.count(k) || fields.size() >= 32) {
            return;
        }
        seen.insert(k);
        fields.emplace_back(k, raw_val);
    };
    add_raw("event", json_quote(event_name));
    add_raw("event_id", json_quote(eid));
    add_raw("session_id", json_quote(sid));
    add_raw("client_time", std::to_string(client_time));
    add_raw("anonymous", has_id ? "false" : "true");
    if (has_id) {
        add_raw("install_id", json_quote(install_id_));
    }

    for (const auto& kv : typed_fields) {
        if (kv.first == "event" || kv.first == "event_id" || kv.first == "install_id" ||
            kv.first == "device_uid" || kv.first == "anonymous") {
            continue;
        }
        add_raw(kv.first, kv.second);
    }
    if (!extra_object_json.empty()) {
        for (const auto& kv : parse_top_level_object(extra_object_json)) {
            if (kv.first == "event" || kv.first == "event_id" || kv.first == "install_id" ||
                kv.first == "device_uid" || kv.first == "anonymous" || kv.first == "session_id" ||
                kv.first == "client_time") {
                continue;
            }
            add_raw(kv.first, kv.second);
        }
    }
    if (!is_launch_event(event_name)) {
        add_raw("platform", json_quote(current_platform()));
        add_raw("sdk_version", json_quote("blazium-defold/1.2.1"));
        if (!language_.empty()) add_raw("language", json_quote(language_));
        if (!app_version_.empty()) add_raw("app_version", json_quote(app_version_));
        if (!engine_version_.empty()) add_raw("engine_version", json_quote(engine_version_));
        if (!os_version_.empty()) add_raw("os_version", json_quote(os_version_));
        if (!config_version_.empty()) add_raw("config_version", json_quote(config_version_));
        const std::string& tv = !player_group_.empty() ? player_group_ : test_version_;
        if (!tv.empty()) add_raw("test_version", json_quote(tv));
        if (!current_screen_.empty()) add_raw("screen", json_quote(current_screen_));
        size_t g_added = 0;
        for (const auto& kv : global_fields_json_) {
            if (g_added >= kMaxGlobalFields) break;
            add_raw(kv.first, kv.second);
            ++g_added;
        }
    }

    std::ostringstream payload;
    payload << "{";
    for (size_t i = 0; i < fields.size(); ++i) {
        if (i > 0) payload << ",";
        payload << json_quote(fields[i].first) << ":" << fields[i].second;
    }
    payload << "}";
    const std::string payload_str = payload.str();
    if (payload_str.size() > kMaxEventBytes) {
        return fail("BAD_REQUEST", "event is larger than 4 KiB");
    }

    QueuedEvent q;
    q.event_id = eid;
    q.event_name = event_name;
    q.queued_at_sec = now_sec;
    q.priority = event_priority(event_name);
    q.agreed = session_agreed_ && has_id;
    q.payload_json = payload_str;
    queue_.push_back(std::move(q));
    prune_and_cap_queue(now_sec);
    save_queue_to_disk();

    if (!closing_ && (editor_test_ || queue_.size() >= flush_threshold_) && !app_id_.empty() && !build_id_.empty()) {
        flush_analytics_queue(now_sec * 1000, false);
    }

    std::ostringstream res;
    res << "{\"event_id\":" << json_quote(eid)
        << ",\"session_id\":" << json_quote(sid)
        << ",\"queued\":true,\"queue_size\":" << queue_.size() << "}";
    return ok_data(res.str());
}

// One request with events. A network thread may finish it, so it has its own lock.
struct EventBatch {
    std::mutex lock;
    bool done = false;
    HttpResponse response;
    std::vector<std::pair<std::string, std::string>> events; // id and name
};

// Events of agreed play sessions and other events never share a request. alive adds a sign of life of the running session.
HttpRequest Client::next_batch(int64_t now_sec, std::vector<std::pair<std::string, std::string>>& events, bool alive) const {
    const std::string app = game_uid_for_events();
    const bool use_public = !app.empty() && !build_id_.empty();
    const bool agreed = alive || (!queue_.empty() && queue_.front().agreed);
    std::ostringstream body;
    body << "{\"partial\":true";
    // The service corrects the event times when this clock is wrong.
    if (use_public) body << ",\"sent_at\":" << now_sec;
    if (editor_) body << ",\"editor\":true";
    if (debug_build_) body << ",\"debug_build\":true";
    if (editor_test_) body << ",\"editor_test\":true";
    if (agreed && use_public) body << ",\"sessions_agreed\":true";
    if (!use_public) {
        body << ",\"kind\":\"events\",\"request_id\":" << json_quote(new_random_hex32());
    }
    body << ",\"events\":[";
    size_t used_bytes = 64;
    for (const auto& queued : queue_) {
        if (queued.agreed != agreed) {
            continue;
        }
        if (events.size() + (alive ? 1 : 0) >= kMaxBatchEvents) {
            break;
        }
        const size_t add = queued.payload_json.size() + (events.empty() ? 0 : 1);
        if (!events.empty() && used_bytes + add > kMaxRequestBytes) {
            break;
        }
        if (!events.empty()) body << ",";
        body << queued.payload_json;
        used_bytes += add;
        events.emplace_back(queued.event_id, queued.event_name);
    }
    if (alive) {
        // Made only now and never stored, so it has no event id. It names no installation.
        if (!events.empty()) body << ",";
        body << "{\"event\":\"session_alive\",\"session_id\":" << json_quote(session_id_) << ",\"client_time\":" << now_sec << ",\"properties\":{";
        if (!current_screen_.empty() && current_screen_.size() <= 255) {
            body << "\"scene\":" << json_quote(current_screen_);
        }
        body << "}}";
        events.emplace_back("", "session_alive");
    }
    body << "]}";

    HttpRequest req;
    req.method = "POST";
    req.body = body.str();
    req.headers["Content-Type"] = "application/json";
    req.headers["Accept"] = "application/json";
    if (use_public) {
        req.url = endpoint_;
        req.headers["X-App-Id"] = app;
        req.headers["X-Build-Id"] = build_id_;
    } else {
        req.url = "https://api.blazium.online/api/v1/private/player/progress";
        req.authorization = "Bearer " + connect_jwt_;
    }
    return req;
}

// Takes the answered events out of the queue. A failure that may pass keeps them and sets the next try.
Result Client::settle_batch(const std::vector<std::pair<std::string, std::string>>& events, const HttpResponse& resp, int64_t now_ms,
                            size_t& sent, size_t& rejected) {
    const auto refused = answer_rows(resp.body, "rejected");
    if (editor_test_ && log_) {
        log_test_answer(events, resp);
    }
    if (reporting_is_off(resp)) {
        // Asking again does not help. The next start of the game tries once more.
        const std::string why = service_message(resp.body);
        reporting_off_ = true;
        rejected += events.size();
        queue_.clear();
        save_queue_to_disk();
        if (log_ && !editor_test_) {
            log_(true, "Blazium analytics: nothing more is sent until the next start. " + why);
        }
        return fail("FEATURE_OFF", why.empty() ? "reporting is off for this project" : why, false);
    }
    std::set<std::string> drop;
    Result out = ok_data("{}");
    if (resp.status >= 200 && resp.status < 300) {
        retry_failures_ = 0;
        next_retry_ms_ = 0;
        rejected += refused.size();
        sent += events.size();
        for (const auto& ev : events) drop.insert(ev.first);
    } else if (resp.status == 0 || resp.status == 429 || resp.status >= 500) {
        ++retry_failures_;
        next_retry_ms_ = now_ms + (resp.retry_after_seconds > 0
                                       ? static_cast<int64_t>(resp.retry_after_seconds) * 1000
                                       : std::min<int64_t>(60000, 1000LL * (1LL << std::min(6, retry_failures_ - 1))));
        const std::string code = resp.status == 429 ? "RATE_LIMITED" : (resp.status == 0 ? "NETWORK" : "SERVER_ERROR");
        out = fail(code, resp.body.empty() ? "analytics delivery will retry later" : resp.body, true);
    } else {
        // Drop only the refused events when the answer names them.
        for (const auto& row : refused) {
            int64_t idx = -1;
            if (find_int64_field(row, "index", idx) && idx >= 0 && static_cast<size_t>(idx) < events.size()) {
                drop.insert(events[static_cast<size_t>(idx)].first);
            }
        }
        if (!drop.empty()) {
            rejected += drop.size();
        } else if (resp.status == 400 || resp.status == 413) {
            for (const auto& ev : events) drop.insert(ev.first);
            rejected += events.size();
            out = fail("BAD_REQUEST", resp.body.empty() ? "analytics batch refused" : resp.body, false);
        } else {
            next_retry_ms_ = now_ms + 60000;
            out = fail("AUTH_REQUIRED", resp.body.empty() ? "analytics credentials refused" : resp.body, false);
        }
    }
    queue_.erase(std::remove_if(queue_.begin(), queue_.end(), [&](const QueuedEvent& ev) { return drop.count(ev.event_id) > 0; }),
                 queue_.end());
    save_queue_to_disk();
    return out;
}

// In test mode the log says for each event if it was accepted, and names a misspelled field.
void Client::log_test_answer(const std::vector<std::pair<std::string, std::string>>& events, const HttpResponse& resp) const {
    std::map<int64_t, std::string> refused;
    std::map<int64_t, std::string> hints;
    int64_t idx = -1;
    for (const auto& row : answer_rows(resp.body, "rejected")) {
        if (find_int64_field(row, "index", idx)) {
            const std::string why = find_string_field(row, "message");
            refused[idx] = why.empty() ? "The service refused it." : why;
        }
    }
    for (const auto& row : answer_rows(resp.body, "results")) {
        std::string raw;
        if (!find_int64_field(row, "index", idx) || !find_raw_field(row, "warnings", raw)) {
            continue;
        }
        for (const auto& item : split_json_array_items(raw)) {
            const std::string hint = find_string_field(parse_top_level_object(item), "message");
            if (!hint.empty()) hints[idx] += " " + hint;
        }
    }
    const bool stored = resp.status >= 200 && resp.status < 300;
    if (!stored && refused.empty()) {
        std::string why = resp.status == 0 ? "The service could not be reached." : service_message(resp.body);
        if (why.empty()) why = "The service answered " + std::to_string(resp.status) + ".";
        log_(true, "[Blazium test] " + (events.empty() ? std::string("events") : events[0].second) + ": not sent. " + why);
        return;
    }
    for (size_t i = 0; i < events.size(); ++i) {
        const std::string line = "[Blazium test] " + events[i].second + ": ";
        const int64_t at = static_cast<int64_t>(i);
        if (refused.count(at)) {
            log_(true, line + "refused. " + refused[at]);
        } else if (stored && hints.count(at)) {
            log_(true, line + "accepted, but" + hints[at]);
        } else if (stored) {
            log_(false, line + "accepted.");
        }
    }
}

void Client::take_batch_answer(int64_t now_ms) {
    if (!sending_) {
        return;
    }
    HttpResponse response;
    {
        std::lock_guard<std::mutex> hold(sending_->lock);
        if (!sending_->done) {
            return;
        }
        response = sending_->response;
    }
    const auto batch = std::move(sending_);
    sending_.reset();
    size_t sent = 0;
    size_t rejected = 0;
    settle_batch(batch->events, response, now_ms, sent, rejected);
}

// Called for each frame of a desktop or phone game. Sends waiting events once a minute, and at once in test mode.
namespace {
void native_run_callbacks();
std::string native_game_uid();
void native_forget_tokens();
Result native_token(const std::string& audience);
}

void Client::update(int64_t now_ms) {
    if (native_ready_) {
        native_run_callbacks();
    }
    if (http_) {
        send_saved_bugs(current_unix_ms(now_ms));
        for (const auto& call : sapi_calls_) {
            step_sapi(*call, current_unix_ms(now_ms));
        }
    }
    step_lobby(current_unix_ms(now_ms));
    for (size_t left = events_.size(); left > 0 && !events_.empty(); --left) {
        const auto event = std::move(events_.front()); // the listener may call the extension
        events_.pop_front();
        emit(event.first, event.second);
    }
    if (!analytics_loaded_ || !http_) {
        return;
    }
    now_ms = current_unix_ms(now_ms);
    take_batch_answer(now_ms);
    if (session_active_ && session_stored_ && consent_allows_tracking() && now_ms / 1000 - session_seen_sec_ >= 60) {
        // If the game is killed, the next start knows how long it ran.
        session_seen_sec_ = now_ms / 1000;
        save_state_to_disk();
    }
    if (sending_ || now_ms < next_retry_ms_) {
        return;
    }
    if (alive_due(now_ms)) {
        send_batch(now_ms, true);
        return;
    }
    if (queue_.empty()) {
        return;
    }
    if (!editor_test_ && queue_.size() < flush_threshold_ && now_ms - last_send_ms_ < 60000) {
        return;
    }
    if ((game_uid_for_events().empty() || build_id_.empty()) && !can_send_login()) {
        return;
    }
    flush_analytics_queue(now_ms, false);
}

// The player agreed, the session runs, and a minute has passed since the last sign of life. Tests are no play sessions.
bool Client::alive_due(int64_t now_ms) const {
    return session_active_ && session_agreed_ && session_stored_ && play_sessions_agreed() && !reporting_off_ && !editor_ && !editor_test_ &&
           !game_uid_for_events().empty() && !build_id_.empty() && now_ms >= next_alive_ms_;
}

// The engine sends on its own thread. update() takes the answer.
void Client::send_batch(int64_t now_ms, bool alive) {
    auto batch = std::make_shared<EventBatch>();
    const HttpRequest req = next_batch(now_ms / 1000, batch->events, alive);
    if (alive) {
        next_alive_ms_ = now_ms + kAliveMs;
    }
    // Events that may not share this request do not wait another minute because of it.
    if (!alive || std::all_of(queue_.begin(), queue_.end(), [](const QueuedEvent& ev) { return ev.agreed; })) {
        last_send_ms_ = now_ms;
    }
    sending_ = batch;
    const bool started = http_(req, [batch](const HttpResponse& response) {
        std::lock_guard<std::mutex> hold(batch->lock);
        batch->response = response;
        batch->done = true;
    });
    if (!started) {
        std::lock_guard<std::mutex> hold(batch->lock);
        batch->done = true;
    }
}

Result Client::flush_analytics_queue(int64_t now_ms, bool force) {
    const int64_t now_sec = now_ms / 1000;
    ensure_analytics_loaded(now_sec);
    take_batch_answer(now_ms);
    if (!consent_allows_tracking()) {
        return ok_data("{\"sent\":0,\"accepted\":0,\"rejected\":0,\"queued\":0}");
    }
    prune_and_cap_queue(now_sec);
    if (queue_.empty()) {
        save_queue_to_disk();
        return ok_data("{\"sent\":0,\"accepted\":0,\"rejected\":0,\"queued\":0}");
    }
    if (!force && now_ms < next_retry_ms_) {
        std::ostringstream ss;
        ss << "{\"sent\":0,\"accepted\":0,\"rejected\":0,\"queued\":" << queue_.size() << ",\"backoff\":true}";
        return ok_data(ss.str());
    }
    if ((game_uid_for_events().empty() || build_id_.empty()) && !can_send_login()) {
        return fail("BAD_REQUEST", "app_id and build_id are required to flush analytics");
    }

    if (http_) {
        if (!sending_) {
            send_batch(now_ms, false);
        }
        std::ostringstream ss;
        ss << "{\"sent\":0,\"accepted\":0,\"rejected\":0,\"queued\":" << queue_.size() << ",\"sending\":" << sending_->events.size() << "}";
        return ok_data(ss.str());
    }

    size_t total_sent = 0;
    size_t total_rejected = 0;
    for (int round = 0; round < 10 && !queue_.empty(); ++round) {
        std::vector<std::pair<std::string, std::string>> events;
        const HttpRequest req = next_batch(now_sec, events);
        const Result settled = settle_batch(events, send_(req), now_ms, total_sent, total_rejected);
        if (!settled.ok) {
            return settled;
        }
    }

    const size_t accepted = total_sent >= total_rejected ? (total_sent - total_rejected) : 0;
    std::ostringstream ss;
    ss << "{\"sent\":" << total_sent
       << ",\"accepted\":" << accepted
       << ",\"rejected\":" << total_rejected
       << ",\"queued\":" << queue_.size() << "}";
    return ok_data(ss.str());
}

Result Client::analytics_dispatch(const CallInput& in) {
    const int64_t now_ms = current_unix_ms(in.now_ms);
    const int64_t now_sec = now_ms / 1000;
    const auto pairs = parse_top_level_object(in.args_json);

    if (in.name == "configure_analytics") {
        const std::string dir = find_string_field(pairs, "storage_dir");
        if (!dir.empty()) {
            set_storage_dir(dir);
        }
        const std::string aid = find_string_field(pairs, "app_id");
        if (!aid.empty()) app_id_ = aid;
        const std::string gid = find_string_field(pairs, "game_uid");
        if (!gid.empty() && app_id_.empty()) app_id_ = gid;
        const std::string bid = find_string_field(pairs, "build_id");
        if (!bid.empty()) build_id_ = bid;
        const std::string av = find_string_field(pairs, "app_version");
        if (!av.empty()) app_version_ = av;
        const std::string ev = find_string_field(pairs, "engine_version");
        if (!ev.empty()) engine_version_ = ev;
        const std::string ov = find_string_field(pairs, "os_version");
        if (!ov.empty()) os_version_ = ov;
        const std::string lang = find_string_field(pairs, "language");
        if (!lang.empty()) language_ = lang;
        const std::string cv = find_string_field(pairs, "config_version");
        if (!cv.empty()) config_version_ = cv;
        const std::string tv = find_string_field(pairs, "test_version");
        if (!tv.empty()) test_version_ = tv;
        const std::string ep = find_string_field(pairs, "endpoint");
        if (!ep.empty()) endpoint_ = ep;
        bool bval = false;
        if (find_bool_field(pairs, "require_consent", bval)) require_consent_ = bval;
        if (find_bool_field(pairs, "debug_build", bval)) debug_build_ = bval;
        if (find_bool_field(pairs, "editor", bval)) editor_ = bval;
        if (find_bool_field(pairs, "editor_test", bval)) editor_test_ = bval;
        int64_t ival = 0;
        if (find_int64_field(pairs, "max_queue_events", ival) && ival > 0) max_queue_events_ = static_cast<size_t>(ival);
        if (find_int64_field(pairs, "max_queue_bytes", ival) && ival >= 4096) max_queue_bytes_ = static_cast<size_t>(ival);
        if (find_int64_field(pairs, "max_queue_age_sec", ival) && ival > 0) max_queue_age_sec_ = ival;
        if (find_int64_field(pairs, "flush_threshold", ival) && ival > 0) flush_threshold_ = static_cast<size_t>(ival);
        ensure_analytics_loaded(now_sec);
        std::ostringstream ss;
        ss << "{\"app_id\":" << json_quote(app_id_)
           << ",\"build_id\":" << json_quote(build_id_)
           << ",\"session_id\":" << json_quote(ensure_session_id())
           << ",\"install_id\":" << json_quote(can_use_install_id() ? install_id_ : "") << "}";
        return ok_data(ss.str());
    }

    ensure_analytics_loaded(now_sec);

    if (in.name == "device_uid") {
        // Never fabricate a fresh unsaved device ID on every start; return the persisted install ID after consent.
        const std::string id = can_use_install_id() ? install_id_ : "";
        device_uid_ = id;
        return ok_data(std::string("{\"device_uid\":") + json_quote(id) + ",\"install_id\":" + json_quote(id) + "}");
    }

    if (in.name == "set_consent") {
        bool granted = false;
        bool found = find_bool_field(pairs, "analytics", granted) || find_bool_field(pairs, "consent", granted);
        if (!found) {
            return fail("BAD_REQUEST", "consent boolean is required");
        }
        bool req = false;
        if (find_bool_field(pairs, "required", req)) {
            require_consent_ = req;
        }
        if (!granted) {
            consent_ = ConsentState::Denied;
            consent_text_ = 0;
            session_agreed_ = false;
            session_stored_ = false;
            queue_.clear();
            install_id_.clear();
            device_uid_.clear();
            save_queue_to_disk();
            save_state_to_disk();
            return ok_data("{\"consent\":\"denied\",\"install_id\":\"\",\"queued\":0}");
        }
        // Only a window that shows the approved words says which text the player read. The same yes again keeps it.
        int64_t text = 0;
        find_int64_field(pairs, "consent_text", text);
        const bool renew = text >= kPlaySessionText && text < 1000 && !play_sessions_agreed() && session_active_;
        if (renew && session_stored_) {
            finish_session(session_seconds(now_sec), now_sec); // under the answer it began with
        }
        if (consent_ != ConsentState::Granted) consent_text_ = 0;
        if (text > 0 && text < 1000) consent_text_ = static_cast<int>(text);
        consent_ = ConsentState::Granted;
        if (!is_hex32(install_id_)) {
            do {
                install_id_ = new_random_hex32();
            } while (install_id_ == session_id_);
        }
        device_uid_ = install_id_;
        if (renew) {
            new_session_id();
            begin_session(now_sec);
        }
        save_state_to_disk();
        return ok_data(std::string("{\"consent\":\"granted\",\"install_id\":") + json_quote(install_id_) +
                       ",\"consent_text\":" + std::to_string(consent_text_) + "}");
    }

    if (in.name == "reset_install_id") {
        if (consent_ != ConsentState::Granted) {
            install_id_.clear();
            device_uid_.clear();
            save_state_to_disk();
            return ok_data("{\"install_id\":\"\"}");
        }
        // A play session belongs to one installation, or it would tie the old id to the new one.
        const bool renew = session_active_ && session_agreed_ && session_stored_;
        if (renew) {
            finish_session(session_seconds(now_sec), now_sec);
        }
        const std::string prev = install_id_;
        do {
            install_id_ = new_random_hex32();
        } while (install_id_ == prev || install_id_ == session_id_);
        device_uid_ = install_id_;
        if (renew) {
            new_session_id();
            begin_session(now_sec);
        }
        save_state_to_disk();
        return ok_data(std::string("{\"install_id\":") + json_quote(install_id_) + "}");
    }

    if (in.name == "delete_my_data") {
        queue_.clear();
        install_id_.clear();
        device_uid_.clear();
        level_attempts_.clear();
        total_playtime_seconds_ = 0;
        session_count_ = 0;
        global_fields_json_.clear();
        player_group_.clear();
        consent_ = ConsentState::Denied;
        consent_text_ = 0;
        session_agreed_ = false;
        session_stored_ = false;
        save_queue_to_disk();
        save_state_to_disk();
        return ok_data("{\"cleared\":true,\"consent\":\"denied\"}");
    }

    if (in.name == "analytics_state") {
        const char* cs = consent_ == ConsentState::Granted ? "granted" : (consent_ == ConsentState::Denied ? "denied" : "unknown");
        std::ostringstream ss;
        ss << "{\"app_id\":" << json_quote(app_id_)
           << ",\"build_id\":" << json_quote(build_id_)
           << ",\"session_id\":" << json_quote(ensure_session_id())
           << ",\"session_active\":" << (session_active_ ? "true" : "false")
           << ",\"install_id\":" << json_quote(can_use_install_id() ? install_id_ : "")
           << ",\"consent\":" << json_quote(cs)
           << ",\"consent_text\":" << consent_text_
           << ",\"play_session_agreed\":" << (session_active_ && session_agreed_ ? "true" : "false")
           << ",\"queued\":" << queue_.size()
           << ",\"total_playtime_seconds\":" << total_playtime_seconds_
           << ",\"session_count\":" << session_count_
           << ",\"current_screen\":" << json_quote(current_screen_)
           << ",\"player_group\":" << json_quote(player_group_) << "}";
        return ok_data(ss.str());
    }

    if (in.name == "set_global_fields") {
        bool clear = false;
        if (find_bool_field(pairs, "clear", clear) && clear) {
            global_fields_json_.clear();
            return ok_data("{\"global_fields\":{}}");
        }
        std::string fields_obj;
        auto src_pairs = find_raw_field(pairs, "fields", fields_obj) ? parse_top_level_object(fields_obj) : pairs;
        auto next = global_fields_json_;
        for (const auto& kv : src_pairs) {
            if (kv.first == "clear" || kv.first == "fields") continue;
            if (kv.second == "null" || kv.second == "\"\"") {
                next.erase(kv.first);
            } else {
                next[kv.first] = kv.second;
            }
        }
        if (next.size() > kMaxGlobalFields) {
            return fail("BAD_REQUEST", "at most 3 global fields are allowed");
        }
        global_fields_json_ = std::move(next);
        std::ostringstream ss;
        ss << "{\"global_fields\":{";
        bool first = true;
        for (const auto& kv : global_fields_json_) {
            if (!first) ss << ",";
            first = false;
            ss << json_quote(kv.first) << ":" << kv.second;
        }
        ss << "}}";
        return ok_data(ss.str());
    }

    if (in.name == "set_player_group") {
        std::string g = find_string_field(pairs, "group");
        if (g.empty()) g = find_string_field(pairs, "test_version");
        player_group_ = trim(g).substr(0, 64);
        return ok_data(std::string("{\"player_group\":") + json_quote(player_group_) + "}");
    }

    if (in.name == "start_session") {
        bool force = false;
        find_bool_field(pairs, "force", force);
        const std::string custom_sid = find_string_field(pairs, "session_id");
        if (is_hex32(custom_sid) && custom_sid != install_id_) {
            session_id_ = custom_sid;
        } else if (force || session_ended_ || !is_hex32(session_id_)) {
            new_session_id();
        }
        return begin_session(now_sec);
    }

    if (in.name == "end_session") {
        int64_t secs = 0;
        if (!find_int64_field(pairs, "seconds", secs)) {
            secs = session_seconds(now_sec);
        }
        secs = std::max<int64_t>(0, std::min<int64_t>(86400, secs));
        const Result ended = finish_session(secs, now_sec);
        const std::string reason = to_lower(trim(find_string_field(pairs, "reason")));
        bool emit_quit = (reason == "quit");
        find_bool_field(pairs, "quit", emit_quit);
        if (ended.ok && emit_quit) {
            enqueue_analytics_event("quit", {}, "", now_sec);
        }
        return ended;
    }

    if (in.name == "boot_ok" || in.name == "first_input") {
        int64_t ms = 0;
        find_int64_field(pairs, "ms", ms);
        ms = std::max<int64_t>(0, std::min<int64_t>(600000, ms));
        return enqueue_analytics_event(in.name, {{"ms", std::to_string(ms)}}, "", now_sec);
    }

    if (in.name == "quit") {
        return enqueue_analytics_event("quit", {}, "", now_sec);
    }

    if (in.name == "record_standard_events") {
        const std::string bid = trim(find_string_field(pairs, "build_id"));
        if (!bid.empty() && build_id_.empty()) {
            build_id_ = bid;
        }
        // Ignore any caller-supplied placeholder device names ("sdk"/"launcher"); the queue uses
        // the real per-game consented install_id (or anonymous=true when consent is not granted).
        std::string ev = to_lower(trim(find_string_field(pairs, "event")));
        if (ev.empty()) {
            ev = to_lower(trim(find_string_field(pairs, "event_name")));
        }
        if (ev.empty()) {
            ev = "session_start";
        }
        if (!is_standard_launch_milestone(ev)) {
            return fail("BAD_REQUEST", "choose a launch event (session_start, boot_ok, first_input, session_end, quit)");
        }
        std::vector<std::pair<std::string, std::string>> typed;
        if (ev == "boot_ok" || ev == "first_input") {
            int64_t ms = 0;
            find_int64_field(pairs, "ms", ms);
            ms = std::max<int64_t>(0, std::min<int64_t>(600000, ms));
            typed.emplace_back("ms", std::to_string(ms));
        } else if (ev == "session_end") {
            int64_t secs = 0;
            if (!find_int64_field(pairs, "seconds", secs)) {
                secs = session_started_sec_ > 0 ? std::max<int64_t>(0, now_sec - session_started_sec_) : 0;
            }
            secs = std::max<int64_t>(0, std::min<int64_t>(86400, secs));
            typed.emplace_back("seconds", std::to_string(secs));
            forget_session();
        } else if (ev == "session_start" && !session_active_) {
            if (session_ended_) new_session_id();
            return begin_session(now_sec);
        }
        return enqueue_analytics_event(ev, typed, "", now_sec);
    }

    if (in.name == "record_standard_batch") {
        const std::string bid = trim(find_string_field(pairs, "build_id"));
        if (!bid.empty() && build_id_.empty()) {
            build_id_ = bid;
        }
        std::string arr_raw;
        if (!find_raw_field(pairs, "events", arr_raw)) {
            return fail("BAD_REQUEST", "events array is required");
        }
        const auto items = split_json_array_items(arr_raw);
        if (items.empty() || items.size() > kMaxBatchEvents) {
            return fail("BAD_REQUEST", "events must contain 1 to 100 launch events");
        }
        size_t queued = 0;
        for (const auto& item : items) {
            std::string ev;
            std::vector<std::pair<std::string, std::string>> typed;
            if (item.size() >= 2 && item.front() == '"' && item.back() == '"') {
                ev = to_lower(trim(unescape_json_string(item.substr(1, item.size() - 2))));
            } else if (!item.empty() && item.front() == '{') {
                const auto obj = parse_top_level_object(item);
                ev = to_lower(trim(find_string_field(obj, "event")));
                if (ev == "boot_ok" || ev == "first_input") {
                    int64_t ms = 0;
                    find_int64_field(obj, "ms", ms);
                    ms = std::max<int64_t>(0, std::min<int64_t>(600000, ms));
                    typed.emplace_back("ms", std::to_string(ms));
                } else if (ev == "session_end") {
                    int64_t secs = 0;
                    if (!find_int64_field(obj, "seconds", secs)) {
                        secs = session_started_sec_ > 0 ? std::max<int64_t>(0, now_sec - session_started_sec_) : 0;
                    }
                    secs = std::max<int64_t>(0, std::min<int64_t>(86400, secs));
                    typed.emplace_back("seconds", std::to_string(secs));
                }
            }
            if (!is_standard_launch_milestone(ev)) {
                return fail("BAD_REQUEST", "choose launch events only (session_start, boot_ok, first_input, session_end, quit)");
            }
            if ((ev == "boot_ok" || ev == "first_input") && typed.empty()) {
                typed.emplace_back("ms", "0");
            } else if (ev == "session_end" && typed.empty()) {
                const int64_t secs = session_started_sec_ > 0 ? std::max<int64_t>(0, std::min<int64_t>(86400, now_sec - session_started_sec_)) : 0;
                typed.emplace_back("seconds", std::to_string(secs));
            }
            if (ev == "session_end") {
                forget_session();
            } else if (ev == "session_start" && !session_active_ && session_ended_) {
                new_session_id();
            }
            const Result r = ev == "session_start" && !session_active_ ? begin_session(now_sec) : enqueue_analytics_event(ev, typed, "", now_sec);
            if (!r.ok) {
                return r;
            }
            if (!reporting_off_) ++queued;
        }
        std::ostringstream ss;
        ss << "{\"queued\":" << queued << ",\"queue_size\":" << queue_.size() << "}";
        return ok_data(ss.str());
    }

    if (in.name == "flush" || in.name == "flush_events") {
        return flush_analytics_queue(now_ms, true);
    }

    if (in.name == "record_event" || in.name == "queue_event" || in.name == "track") {
        std::string ev_name = to_lower(trim(find_string_field(pairs, "name")));
        if (ev_name.empty()) {
            ev_name = to_lower(trim(find_string_field(pairs, "event")));
        }
        if (ev_name.empty() || ev_name.size() > 128) {
            return fail("BAD_REQUEST", "event name is required");
        }
        std::vector<std::pair<std::string, std::string>> typed;
        std::string fields_obj;
        if (find_raw_field(pairs, "fields", fields_obj)) {
            for (const auto& kv : parse_top_level_object(fields_obj)) {
                typed.push_back(kv);
            }
        }
        std::string props_obj;
        if (find_raw_field(pairs, "properties", props_obj)) {
            for (const auto& kv : parse_top_level_object(props_obj)) {
                typed.push_back(kv);
            }
        }
        for (const auto& kv : pairs) {
            if (kv.first == "name" || kv.first == "event" || kv.first == "fields" || kv.first == "properties") {
                continue;
            }
            typed.push_back(kv);
        }
        return enqueue_analytics_event(ev_name, typed, "", now_sec);
    }

    auto pick = [&](const std::vector<std::string>& allowed) {
        std::vector<std::pair<std::string, std::string>> out;
        for (const auto& key : allowed) {
            std::string raw;
            if (find_raw_field(pairs, key, raw) && raw != "null") {
                out.emplace_back(key, raw);
            }
        }
        return out;
    };

    if (in.name == "level_start" || in.name == "level_complete" || in.name == "level_fail") {
        const std::string level = trim(find_string_field(pairs, "level"));
        if (level.empty()) {
            return fail("BAD_REQUEST", "level is required");
        }
        auto typed = pick({"world", "stage", "score", "attempt", "seconds", "reason"});
        typed.emplace_back("level", json_quote(level));
        std::string existing_attempt;
        if (in.name == "level_start") {
            const int64_t next_attempt = level_attempts_[level] + 1;
            level_attempts_[level] = next_attempt;
            save_state_to_disk();
            if (!find_raw_field(pairs, "attempt", existing_attempt)) {
                typed.emplace_back("attempt", std::to_string(next_attempt));
            }
        } else if (!find_raw_field(pairs, "attempt", existing_attempt)) {
            const int64_t cur = level_attempts_.count(level) ? level_attempts_[level] : 1;
            typed.emplace_back("attempt", std::to_string(cur));
        }
        return enqueue_analytics_event(in.name, typed, "", now_sec);
    }

    if (in.name == "currency_earned" || in.name == "currency_spent") {
        const std::string currency = trim(find_string_field(pairs, "currency"));
        double amount = 0;
        if (currency.empty()) {
            return fail("BAD_REQUEST", "currency is required");
        }
        if (!find_double_field(pairs, "amount", amount) || amount <= 0) {
            return fail("BAD_REQUEST", "amount must be greater than 0");
        }
        auto typed = pick({"amount", "item_type", "item_id", "balance"});
        typed.emplace_back("currency", json_quote(currency));
        return enqueue_analytics_event(in.name, typed, "", now_sec);
    }

    if (in.name == "item_acquired" || in.name == "item_used") {
        const std::string item_id = trim(find_string_field(pairs, "item_id"));
        if (item_id.empty()) {
            return fail("BAD_REQUEST", "item_id is required");
        }
        auto typed = pick({"item_type", "amount", "source"});
        typed.emplace_back("item_id", json_quote(item_id));
        return enqueue_analytics_event(in.name, typed, "", now_sec);
    }

    if (in.name == "match_start" || in.name == "match_end") {
        auto typed = pick({"mode", "map", "result", "score", "seconds", "players"});
        return enqueue_analytics_event(in.name, typed, "", now_sec);
    }

    if (in.name == "tutorial_step") {
        std::string step_raw;
        if (!find_raw_field(pairs, "step", step_raw) || step_raw == "null" || step_raw == "\"\"") {
            return fail("BAD_REQUEST", "step is required");
        }
        auto typed = pick({"step", "name", "completed"});
        return enqueue_analytics_event("tutorial_step", typed, "", now_sec);
    }

    if (in.name == "ui_action") {
        const std::string name = trim(find_string_field(pairs, "name"));
        if (name.empty()) {
            return fail("BAD_REQUEST", "name is required");
        }
        auto typed = pick({"screen"});
        typed.emplace_back("name", json_quote(name));
        return enqueue_analytics_event("ui_action", typed, "", now_sec);
    }

    if (in.name == "screen") {
        std::string sc = trim(find_string_field(pairs, "screen"));
        if (sc.empty()) sc = trim(find_string_field(pairs, "name"));
        if (sc.empty()) {
            return fail("BAD_REQUEST", "screen name is required");
        }
        current_screen_ = sc;
        std::vector<std::pair<std::string, std::string>> typed = {
            {"name", json_quote("screen_view")},
            {"screen", json_quote(sc)},
        };
        std::string fields_obj;
        find_raw_field(pairs, "fields", fields_obj);
        return enqueue_analytics_event("ui_action", typed, fields_obj, now_sec);
    }

    if (in.name == "purchase") {
        const std::string currency = to_upper(trim(find_string_field(pairs, "currency")));
        const std::string item_id = trim(find_string_field(pairs, "item_id"));
        double amount = 0;
        const bool iso_ok = currency.size() == 3 &&
                            std::isalpha(static_cast<unsigned char>(currency[0])) &&
                            std::isalpha(static_cast<unsigned char>(currency[1])) &&
                            std::isalpha(static_cast<unsigned char>(currency[2]));
        if (!iso_ok) {
            return fail("BAD_REQUEST", "currency must be a 3-letter ISO code");
        }
        if (!find_double_field(pairs, "amount", amount) || amount <= 0 || std::floor(amount) != amount) {
            return fail("BAD_REQUEST", "amount must be positive integer cents");
        }
        if (item_id.empty()) {
            return fail("BAD_REQUEST", "item_id is required");
        }
        auto typed = pick({"item_type", "place", "store", "transaction_id"});
        typed.emplace_back("currency", json_quote(currency));
        typed.emplace_back("amount", std::to_string(static_cast<int64_t>(amount)));
        typed.emplace_back("item_id", json_quote(item_id));
        return enqueue_analytics_event("purchase", typed, "", now_sec);
    }

    if (in.name == "ad_event") {
        const std::string action = trim(find_string_field(pairs, "action"));
        const std::string ad_type = trim(find_string_field(pairs, "ad_type"));
        if (action.empty() || ad_type.empty()) {
            return fail("BAD_REQUEST", "action and ad_type are required");
        }
        auto typed = pick({"network", "placement", "revenue", "currency", "reason", "seconds"});
        typed.emplace_back("action", json_quote(action));
        typed.emplace_back("ad_type", json_quote(ad_type));
        return enqueue_analytics_event("ad_event", typed, "", now_sec);
    }

    if (in.name == "error_event") {
        const std::string severity = trim(find_string_field(pairs, "severity"));
        const std::string message = trim(find_string_field(pairs, "message"));
        if (severity.empty() || message.empty()) {
            return fail("BAD_REQUEST", "severity and message are required");
        }
        auto typed = pick({"where"});
        typed.emplace_back("severity", json_quote(severity));
        typed.emplace_back("message", json_quote(message));
        return enqueue_analytics_event("error_event", typed, "", now_sec);
    }

    return fail("BAD_REQUEST", "unknown analytics action");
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
    if (!sent) {
        return fail("NETWORK", "the lobby could not be reached", true);
    }
    return ok_data(std::string("{\"ticket\":\"") + json_escape(ticket) + "\",\"lobby\":\"" + json_escape(lobby_id) +
                   "\",\"frame\":\"" + json_escape(frame) + "\",\"socket\":" + (sent ? "true" : "false") + "}");
#endif
}

void Client::emit(const std::string& event, const std::string& json) {
    if (listener_ && known_event(event)) {
        const auto listener = listener_; // it may replace itself
        listener(event, json);
    }
}

void Client::emit_later(const std::string& event, const std::string& json) {
    if (!listener_ || !known_event(event)) {
        return;
    }
    if (events_.size() >= 256) {
        events_.pop_front();
    }
    events_.emplace_back(event, json);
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

// Older libraries do not know this call. Register only the game's storage folder,
// never a folder derived from a caller-supplied screenshot path.
void native_user_dir(const std::string& dir) {
    using SetDir = const char* (*)(const char*);
    if (auto set_dir = reinterpret_cast<SetDir>(native_symbol("BlaziumAPI_SetUserDir"))) {
        set_dir(dir.c_str());
    }
}

// The library names its functions in its own way and takes separate arguments, so the calls for bug
// reports are written out. "" means this library does not have the function.
std::string native_bug_report(const std::string& message, const std::string& version, const std::string& os,
                              const std::string& arch, const std::string& log, const std::string& build,
                              const std::string& shot, bool& sent_files) {
    using Full = const char* (*)(const char*, const char*, const char*, const char*, const char*, const char*, const char*);
    using Short = const char* (*)(const char*, const char*, const char*, const char*, const char*);
    sent_files = false;
    const char* text = nullptr;
    if (auto fn = reinterpret_cast<Full>(native_symbol("BlaziumAPI_ReportInGameBug"))) {
        sent_files = true;
        text = fn(message.c_str(), version.c_str(), os.c_str(), arch.c_str(), log.c_str(), build.c_str(), shot.c_str());
    } else if (auto old = reinterpret_cast<Short>(native_symbol("BlaziumAPI_ReportBug"))) {
        text = old(message.c_str(), version.c_str(), os.c_str(), arch.c_str(), log.c_str());
    }
    return text ? text : "";
}

Result native_answer(const std::string& text) {
    const auto pairs = parse_top_level_object(text);
    bool ok = true;
    if (find_bool_field(pairs, "ok", ok) && !ok) {
        const std::string code = find_string_field(pairs, "code");
        const std::string error = find_string_field(pairs, "error");
        return fail(code.empty() ? "request_failed" : code, error.empty() ? "the launcher refused the request" : error);
    }
    return ok_data(text.empty() ? "{}" : text);
}

// These are the functions of blazium_api_flat.h. The library copies nothing out of the strings after the call.
template <typename... Args>
Result native_text(const char* symbol, Args... args) {
    auto fn = reinterpret_cast<const char* (*)(Args...)>(native_symbol(symbol));
    if (fn == nullptr) {
        return fail("library_too_old", std::string(symbol) + " is missing");
    }
    const char* text = fn(args...);
    return native_answer(text ? text : "");
}

template <typename... Args>
Result native_void(const char* symbol, Args... args) {
    auto fn = reinterpret_cast<void (*)(Args...)>(native_symbol(symbol));
    if (fn == nullptr) {
        return fail("library_too_old", std::string(symbol) + " is missing");
    }
    fn(args...);
    return ok_data("{}");
}

// Who is signed in, with the names that the browser uses, and in "login" how far a sign-in is.
Result native_player() {
    auto logged = reinterpret_cast<int (*)()>(native_symbol("BlaziumAPI_IBlaziumUser_BLoggedOn"));
    if (logged == nullptr) {
        return fail("library_too_old", "BlaziumAPI_IBlaziumUser_BLoggedOn is missing");
    }
    const bool on = logged() != 0;
    std::string out = std::string("{\"signed_in\":") + (on ? "true" : "false") + ",\"guest\":" + (on ? "false" : "true");
    auto add = [&](const char* name, const char* symbol) {
        auto fn = reinterpret_cast<const char* (*)()>(native_symbol(symbol));
        const char* text = fn ? fn() : nullptr;
        if (text != nullptr && text[0] != 0) {
            out += std::string(",\"") + name + "\":" + json_quote(text);
        }
    };
    if (on) {
        add("user_id", "BlaziumAPI_IBlaziumUser_GetUserUid");
        add("display_name", "BlaziumAPI_IBlaziumUser_GetDisplayName");
        add("avatar_url", "BlaziumAPI_IBlaziumUser_GetAvatarUrl");
        add("username", "BlaziumAPI_IBlaziumUser_GetUsername");
    }
    add("game_uid", "BlaziumAPI_IBlaziumUser_GetGameUid");
    if (auto fn = reinterpret_cast<const char* (*)()>(native_symbol("BlaziumAPI_LoginState"))) {
        const char* text = fn();
        if (text != nullptr && text[0] == '{') {
            out += std::string(",\"login\":") + text;
        }
    }
    return ok_data(out + "}");
}

Result native_token(const std::string& audience) {
    const Result answer = native_text("BlaziumAPI_RequestToken", audience.c_str());
    if (!answer.ok || answer.data_json.size() <= 2) {
        return answer;
    }
    return ok_data("{\"data\":" + answer.data_json + "," + answer.data_json.substr(1));
}

// The library has its own names and takes separate arguments, so each call is written out. ready is true
// after init: the library knows the game and the player only then.
Result call_native(const CallInput& in, bool ready) {
    if (native_symbol("BlaziumAPI_InitFlat") == nullptr) {
        return fail("library_not_loaded", "blazium_api is not loaded");
    }
    const auto args = parse_top_level_object(in.args_json);
    const auto text = [&](const char* name) { return find_string_field(args, name); };
    const auto number = [&](const char* name) {
        int64_t value = 0;
        find_int64_field(args, name, value);
        return value;
    };
    const auto raw = [&](const char* name, const char* otherwise) {
        std::string value;
        return find_raw_field(args, name, value) ? value : std::string(otherwise);
    };
    const std::string& name = in.name;

    if (in.table == "games") {
        if (name == "init") {
            char err[1024] = {}; // BlaziumErrMsg
            const int code = reinterpret_cast<int (*)(char*)>(native_symbol("BlaziumAPI_InitFlat"))(err);
            return code == 0 ? ok_data("{}") : fail("FailedGeneric", err[0] ? err : "init failed");
        }
        // A server has its own key and no player, so these need no init.
        const std::string key = text("server_key"), user = text("user_uid"), slug = text("slug");
        if (name == "server_unlock_achievement") {
            return native_text("BlaziumGameServer_UnlockAchievement", key.c_str(), user.c_str(), slug.c_str());
        }
        if (name == "server_set_stat") {
            return native_text("BlaziumGameServer_SetStat", key.c_str(), user.c_str(), slug.c_str(), number("value"));
        }
        if (name == "server_record_event") {
            return native_text("BlaziumGameServer_RecordEvent", key.c_str(), user.c_str(), text("name").c_str());
        }
        if (name == "server_progress") {
            return native_text("BlaziumAPI_ServerProgressRead", key.c_str(), user.c_str());
        }
    }
    if (!ready) {
        return fail("not_initialized", "call blazium.games.init first");
    }
    if (in.table == "games") {
        const std::string slug = text("slug"), request = text("request_id"), item = text("item_id");
        if (name == "shutdown") {
            return native_void("BlaziumAPI_Shutdown");
        }
        if (name == "start_login") {
            return native_text("BlaziumAPI_StartLogin");
        }
        if (name == "cancel_login") {
            return native_text("BlaziumAPI_CancelLogin");
        }
        if (name == "logout") {
            return native_text("BlaziumAPI_Logout");
        }
        if (name == "restore_session" || name == "restore_session_from") {
            // Without a token: init has already put back the session that the library saved.
            const std::string token = text("token");
            return token.empty() ? native_player() : native_text("BlaziumAPI_RestoreSession", token.c_str());
        }
        if (name == "export_session") {
            auto fn = reinterpret_cast<const char* (*)()>(native_symbol("BlaziumAPI_ExportSession"));
            if (fn == nullptr) {
                return fail("library_too_old", "BlaziumAPI_ExportSession is missing");
            }
            const char* token = fn(); // the token itself, not JSON
            return ok_data("{\"jwt\":" + json_quote(token ? token : "") + "}");
        }
        // The library renews the session by itself, so refresh_session only says who is signed in.
        if (name == "is_signed_in" || name == "refresh_session" || name == "logged_on" || name == "user_uid" ||
            name == "display_name" || name == "avatar_url" || name == "username") {
            return native_player();
        }
        if (name == "sign_in_with_steam_ticket") {
            return native_text("BlaziumAPI_SignInWithSteamTicket", text("ticket").c_str());
        }
        if (name == "request_scoped_token") {
            const std::string audience = text("audience");
            return native_token(audience.empty() ? "lobby" : audience);
        }
        if (name == "forget_scoped_tokens") {
            return native_void("BlaziumAPI_ForgetTokens");
        }
        if (name == "bug_notices") {
            return native_text("BlaziumAPI_BugNotices");
        }
        if (name == "ack_bug_notices") {
            return native_text("BlaziumAPI_AckBugNotices", raw("uids", "[]").c_str());
        }
        if (name == "patch_notices") {
            return native_text("BlaziumAPI_PatchNotices");
        }
        if (name == "ack_patch_notices") {
            return native_text("BlaziumAPI_AckPatchNotices", raw("uids", "[]").c_str());
        }
        if (name == "ownership") {
            return native_text("BlaziumAPI_Ownership", text("edition").c_str(), text("listing_uid").c_str());
        }
        if (name == "progress") {
            return native_text("BlaziumAPI_Progress");
        }
        if (name == "unlock_achievement") {
            return native_text("BlaziumAPI_UnlockAchievement", slug.c_str());
        }
        if (name == "set_stat") {
            return native_text("BlaziumAPI_SetStat", slug.c_str(), number("value"));
        }
        if (name == "set_presence") {
            return native_text("BlaziumAPI_SetPresence", text("status").c_str());
        }
        if (name == "transfer_item") {
            return native_text("BlaziumAPI_TransferItem", raw("item_ids", "[]").c_str(), number("itemdef_id"), number("count"),
                               text("direction").c_str(), request.c_str());
        }
        if (name == "socket_item") {
            return native_text("BlaziumAPI_SocketItem", text("parent_id").c_str(), text("child_id").c_str(), number("index"), request.c_str());
        }
        if (name == "unsocket_item") {
            return native_text("BlaziumAPI_UnsocketItem", text("child_id").c_str(), request.c_str());
        }
        if (name == "set_item_stats") {
            return native_text("BlaziumAPI_SetItemStats", item.c_str(), raw("stats", "{}").c_str(), request.c_str());
        }
        if (name == "use_item") {
            return native_text("BlaziumAPI_UseItem", item.c_str(), request.c_str());
        }
    } else if (in.table == "lobby") {
        if (name == "create_lobby") {
            return native_text("BlaziumAPI_CreateLobby", text("lobby_type").c_str());
        }
        if (name == "join_lobby") {
            return native_text("BlaziumAPI_JoinLobby", text("lobby_id").c_str());
        }
        if (name == "leave_lobby") {
            return native_text("BlaziumAPI_LeaveLobby");
        }
    } else if (name == "fetch_ice" || name == "ice_servers") {
        return native_text("BlaziumAPI_FetchIce", text("session_id").c_str());
    } else if (name == "prompt_sign_in") {
        return native_text("BlaziumAPI_StartLogin");
    } else if (name == "lobby_token") {
        return native_token("lobby");
    }
    return fail("not_supported", "blazium_api has no function for " + in.table + "." + name);
}

void native_run_callbacks() {
    if (auto fn = reinterpret_cast<void (*)()>(native_symbol("BlaziumAPI_RunCallbacks"))) {
        fn();
    }
}

std::string native_game_uid() {
    auto fn = reinterpret_cast<const char* (*)()>(native_symbol("BlaziumAPI_IBlaziumUser_GetGameUid"));
    const char* text = fn ? fn() : nullptr;
    return text ? text : "";
}

void native_forget_tokens() {
    if (auto fn = reinterpret_cast<void (*)()>(native_symbol("BlaziumAPI_ForgetTokens"))) {
        fn();
    }
}

const char* const kNeedsLibrary = "without the blazium_api library this works on HTML5 only";
constexpr const char* kServerNotChecked =
    "nothing was sent: on macOS and iOS Defold does not check who the server is. The README says how to turn these calls on anyway";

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
    if (start && !can_wait_ && !socket_) {
        // Nothing here can carry the sign-in. With the library, call_native says that init is missing.
        return native_symbol("BlaziumAPI_InitFlat") == nullptr ? fail("not_supported", kNeedsLibrary) : skip;
    }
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
        const std::string game = field(in.args_json, "game_uid");
        if (!game.empty()) {
            connect_game_uid_ = game;
        }
        return ok_data(connect_jwt_.empty() ? "{}" : std::string("{\"jwt\":\"") + connect_jwt_ + "\"}");
    }
    if (in.table == "games" && in.name == "export_session") {
        return ok_data(std::string("{\"jwt\":\"") + connect_jwt_ + "\"}");
    }
    if (in.table == "games" && in.name == "logout") {
        if (!login_allowed_) {
            // This device has not sent the login to the service.
        } else if (http_) {
            HttpRequest leave;
            leave.method = "POST";
            leave.url = "https://api.blazium.online/api/v1/private/logout";
            leave.authorization = "Bearer " + connect_jwt_;
            http_(leave, [](const HttpResponse&) {});
        } else {
            bearer("POST", "https://api.blazium.online/api/v1/private/logout", "");
        }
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
        if (!can_wait_) {
            return fail("not_supported", kNeedsLibrary);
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
    const std::string game = game_uid();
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
    } else if (in.name == "unlock_achievement" || in.name == "set_stat") {
        url = api + "/private/player/progress";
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
    if (!can_wait_) {
        return fail("not_supported", kNeedsLibrary);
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
    if (in.name == "request_scoped_token") {
        // The service puts its answer into "data". The browser gives the token itself, so give it here too.
        std::string data;
        if (find_raw_field(parse_top_level_object(response.body), "data", data) && data.size() > 2 && data[0] == '{') {
            return ok_data("{\"data\":" + data + "," + data.substr(1));
        }
    }
    return ok_data(response.body.empty() ? "{}" : response.body);
#endif
}

Result page_answer(const std::string& text) {
    const auto pairs = parse_top_level_object(text);
    bool ok = false;
    if (find_bool_field(pairs, "ok", ok) && ok) {
        return ok_data(text);
    }
    std::string error;
    find_raw_field(pairs, "error", error);
    const auto detail = parse_top_level_object(error);
    const std::string code = find_string_field(detail, "code");
    std::string message = find_string_field(detail, "message");
    if (message.empty()) {
        message = text.empty() ? "window.Blazium is not available" : text;
    }
    bool retryable = false;
    find_bool_field(detail, "retryable", retryable);
    Result out = fail(code.empty() ? "NO_HOST" : code, message, retryable);
    std::string more;
    int64_t status = 0;
    find_raw_field(detail, "details", more);
    find_int64_field(parse_top_level_object(more), "status", status);
    out.key = find_string_field(parse_top_level_object(more), "key");
    out.status = static_cast<int>(status);
    return out;
}

namespace {

// FIPS 180-4. Only to mark who wrote a saved report without naming the account.
std::string sha256_hex(const std::string& text) {
    uint32_t h[8];
    uint32_t k[64];
    int primes = 0;
    for (int n = 2; primes < 64; ++n) {
        bool prime = true;
        for (int d = 2; d * d <= n; ++d) {
            prime = prime && n % d != 0;
        }
        if (prime) {
            auto bits = [](double root) { return static_cast<uint32_t>((root - std::floor(root)) * 4294967296.0); };
            if (primes < 8) {
                h[primes] = bits(std::sqrt(static_cast<double>(n)));
            }
            k[primes++] = bits(std::cbrt(static_cast<double>(n)));
        }
    }
    std::string data = text;
    data.push_back(static_cast<char>(0x80));
    data.resize((data.size() + 8 + 63) / 64 * 64, '\0');
    for (int i = 0; i < 8; ++i) {
        data[data.size() - 1 - i] = static_cast<char>(static_cast<uint64_t>(text.size()) * 8 >> (8 * i));
    }
    auto turn = [](uint32_t v, int n) { return v >> n | v << (32 - n); };
    for (size_t at = 0; at < data.size(); at += 64) {
        uint32_t w[64];
        for (int i = 0; i < 16; ++i) {
            w[i] = 0;
            for (int b = 0; b < 4; ++b) {
                w[i] = w[i] << 8 | static_cast<unsigned char>(data[at + i * 4 + b]);
            }
        }
        for (int i = 16; i < 64; ++i) {
            w[i] = w[i - 16] + (turn(w[i - 15], 7) ^ turn(w[i - 15], 18) ^ w[i - 15] >> 3) + w[i - 7] +
                   (turn(w[i - 2], 17) ^ turn(w[i - 2], 19) ^ w[i - 2] >> 10);
        }
        uint32_t v[8];
        std::copy(h, h + 8, v);
        for (int i = 0; i < 64; ++i) {
            const uint32_t a = v[7] + (turn(v[4], 6) ^ turn(v[4], 11) ^ turn(v[4], 25)) + ((v[4] & v[5]) ^ (~v[4] & v[6])) + k[i] + w[i];
            const uint32_t b = (turn(v[0], 2) ^ turn(v[0], 13) ^ turn(v[0], 22)) + ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]));
            for (int j = 7; j > 0; --j) {
                v[j] = v[j - 1];
            }
            v[4] += a;
            v[0] = a + b;
        }
        for (int i = 0; i < 8; ++i) {
            h[i] += v[i];
        }
    }
    std::string out;
    for (uint32_t word : h) {
        for (int i = 28; i >= 0; i -= 4) {
            out.push_back("0123456789abcdef"[word >> i & 15]);
        }
    }
    return out;
}

// Who a session token is for, as the token itself says. The service decides whether it is valid.
std::string token_user(const std::string& jwt) {
    const size_t first = jwt.find('.');
    const size_t second = first == std::string::npos ? first : jwt.find('.', first + 1);
    if (second == std::string::npos) {
        return "";
    }
    std::string payload;
    uint32_t bits = 0;
    int count = 0;
    for (size_t i = first + 1; i < second; ++i) {
        const char c = jwt[i];
        const int value = c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 : c == '-' ? 62 : c == '_' ? 63 : -1;
        if (value < 0) {
            return "";
        }
        bits = bits << 6 | static_cast<uint32_t>(value);
        count += 6;
        if (count >= 8) {
            count -= 8;
            payload.push_back(static_cast<char>(bits >> count & 0xff));
        }
    }
    const auto pairs = parse_top_level_object(payload);
    const std::string user = find_string_field(pairs, "user_uid");
    return user.empty() ? find_string_field(pairs, "uid") : user;
}

} // namespace

struct BugReport {
    std::mutex lock;
    std::string id;
    std::string state = "sending"; // sending, sent or failed
    std::string bug_uid;
    std::string code;
    std::string message;
    std::string missing; // reason the screenshot was left out, or ""
    bool retryable = false;

    void finish(int status, const std::string& body) {
        const auto pairs = parse_top_level_object(body);
        std::string data;
        const bool wrapped = find_raw_field(pairs, "data", data) && !data.empty() && data[0] == '{';
        const std::string uid = find_string_field(wrapped ? parse_top_level_object(data) : pairs, "bug_uid");
        std::lock_guard<std::mutex> hold(lock);
        if (status >= 200 && status < 300) {
            state = "sent";
            bug_uid = uid;
            return;
        }
        state = "failed";
        retryable = status == 0 || status == 429 || status >= 500;
        code = status == 0 ? "NETWORK" : "http_" + std::to_string(status);
        message = service_message(body);
        if (message.empty()) {
            message = status == 0 ? "the service could not be reached" : "the report was refused";
        }
    }

    void finish(const Result& result) {
        if (result.ok) {
            finish(200, result.data_json);
            return;
        }
        std::lock_guard<std::mutex> hold(lock);
        state = "failed";
        code = result.code;
        message = result.message;
        retryable = result.retryable;
    }

    std::string json() {
        std::lock_guard<std::mutex> hold(lock);
        std::string out = "{\"state\":" + json_quote(state) + ",\"pending\":" + (state == "sending" ? "true" : "false") +
                          ",\"report_id\":" + json_quote(id);
        if (state == "sent") {
            out += ",\"bug_uid\":" + json_quote(bug_uid);
        }
        if (state == "failed") {
            out += ",\"code\":" + json_quote(code) + ",\"message\":" + json_quote(message) +
                   ",\"retryable\":" + (retryable ? "true" : "false");
        }
        out += ",\"screenshot_missing\":" + json_quote(missing);
        return out + "}";
    }
};

namespace {

constexpr size_t kMaxBugMessage = 4000;
constexpr size_t kMaxBugLog = 512 * 1024;
constexpr int kSavedBugs = 5;
constexpr int64_t kSavedBugMaxAge = 7 * 24 * 3600;

size_t count_characters(const std::string& text) {
    size_t count = 0;
    for (unsigned char c : text) {
        count += (c & 0xC0) != 0x80 ? 1 : 0;
    }
    return count;
}

// Keeps the end of a log: from its first whole line, or from its first whole character.
std::string log_end(const std::string& log) {
    if (log.size() <= kMaxBugLog) {
        return log;
    }
    size_t at = log.size() - kMaxBugLog;
    const size_t line = log.find('\n', at);
    if (line != std::string::npos && line + 1 < log.size()) {
        return log.substr(line + 1);
    }
    while (at < log.size() && (static_cast<unsigned char>(log[at]) & 0xC0) == 0x80) {
        ++at;
    }
    return log.substr(at);
}

} // namespace

std::string base64(const std::string& in) {
    static const char* table = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve((in.size() + 2) / 3 * 4);
    for (size_t i = 0; i < in.size(); i += 3) {
        const size_t left = in.size() - i;
        const uint32_t v = (static_cast<uint32_t>(static_cast<unsigned char>(in[i])) << 16) |
                           (left > 1 ? static_cast<uint32_t>(static_cast<unsigned char>(in[i + 1])) << 8 : 0u) |
                           (left > 2 ? static_cast<uint32_t>(static_cast<unsigned char>(in[i + 2])) : 0u);
        out += table[(v >> 18) & 63];
        out += table[(v >> 12) & 63];
        out += left > 1 ? table[(v >> 6) & 63] : '=';
        out += left > 2 ? table[v & 63] : '=';
    }
    return out;
}

namespace {

// Reads a PNG, JPEG or WebP. type stays "" and reason says why when it cannot be sent.
std::string read_picture(const std::string& path, size_t most, std::string& type, std::string& reason) {
    std::error_code error;
    const std::filesystem::path file = std::filesystem::u8path(path);
    const auto size = std::filesystem::file_size(file, error);
    if (error) {
        reason = "the file could not be read";
        return "";
    }
    if (size > most) {
        reason = "the file is larger than " + std::to_string(most / (1024 * 1024)) + " MiB";
        return "";
    }
    std::ifstream stream(file, std::ios::binary);
    std::string bytes((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
    if (bytes.compare(0, 8, "\x89PNG\r\n\x1a\n") == 0) {
        type = "png";
    } else if (bytes.compare(0, 3, "\xff\xd8\xff") == 0) {
        type = "jpeg";
    } else if (bytes.size() >= 12 && bytes.compare(0, 4, "RIFF") == 0 && bytes.compare(8, 4, "WEBP") == 0) {
        type = "webp";
    } else {
        reason = "the file is not a PNG, JPEG or WebP";
        return "";
    }
    return bytes;
}

bool valid_send_key(const std::string& key) {
    if (key.size() < 16 || key.size() > 128) {
        return false;
    }
    for (unsigned char c : key) {
        if (!std::isalnum(c) && c != '.' && c != '_' && c != ':' && c != '-') {
            return false;
        }
    }
    return true;
}

} // namespace

void Client::set_http(HttpStart http) {
    http_ = std::move(http);
}

void Client::set_log(std::function<void(bool, const std::string&)> log) {
    log_ = std::move(log);
}

void Client::set_debug_engine(bool debug) {
    debug_build_ = debug;
    editor_test_ = debug;
}

HttpRequest Client::bug_request(const BugText& bug, const std::string& picture, const std::string& type, const std::string& id, bool signed_in) const {
    const std::string boundary = "blazium-" + new_random_hex32();
    HttpRequest request;
    request.method = "POST";
    auto part = [&](const char* name, const std::string& value) {
        if (!value.empty()) {
            request.body += "--" + boundary + "\r\nContent-Disposition: form-data; name=\"" + name + "\"\r\n\r\n" + value + "\r\n";
        }
    };
    part("message", bug.message);
    part("client_version", bug.version);
    part("os", bug.os);
    part("arch", bug.arch);
    part("log", bug.log);
    part("session_id", bug.session);
    if (debug_build_) {
        part("debug_build", "true");
    }
    if (!picture.empty()) {
        request.body += "--" + boundary + "\r\nContent-Disposition: form-data; name=\"screenshot\"; filename=\"screenshot." + type +
                        "\"\r\nContent-Type: image/" + type + "\r\n\r\n" + picture + "\r\n";
    }
    request.body += "--" + boundary + "--\r\n";
    request.headers["Content-Type"] = "multipart/form-data; boundary=" + boundary;
    request.headers["Accept"] = "application/json";
    request.headers["X-App-Id"] = game_uid();
    if (!bug.build.empty()) {
        request.headers["X-Build-Id"] = bug.build;
    }
    request.idempotency_key = id;
    const std::string api = "https://api.blazium.online/api/v1";
    if (signed_in) {
        request.url = api + "/games/" + game_uid() + "/bugs";
        request.authorization = "Bearer " + connect_jwt_;
    } else {
        request.url = api + "/public/bugs";
    }
    return request;
}

// ---- reports written without a connection ----------------------------------------------------------

// One file for each waiting report: a line of JSON, then the picture. It names no account.
std::string Client::saved_bug_file(int slot) const {
    std::string name;
    for (unsigned char c : game_uid()) {
        name.push_back(std::isalnum(c) || c == '-' || c == '_' ? static_cast<char>(c) : '_');
    }
    const std::string dir = resolved_storage_dir();
    return name.empty() || dir.empty() ? "" : (std::filesystem::u8path(dir) / ("bug-" + name + "-" + std::to_string(slot))).u8string();
}

// A report that is too old or cannot be read is deleted.
bool Client::read_saved_bug(const std::string& path, int64_t now_sec, SavedBug& out) const {
    std::string raw;
    {
        std::ifstream file(std::filesystem::u8path(path), std::ios::binary);
        if (path.empty() || !file) {
            return false;
        }
        raw.assign((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    }
    const size_t line = raw.find('\n');
    if (line != std::string::npos) {
        const auto pairs = parse_top_level_object(raw.substr(0, line));
        out.id = find_string_field(pairs, "id");
        out.owner = find_string_field(pairs, "owner");
        out.type = find_string_field(pairs, "picture");
        out.text = {find_string_field(pairs, "message"), find_string_field(pairs, "client_version"), find_string_field(pairs, "os"),
                    find_string_field(pairs, "arch"), find_string_field(pairs, "log"), find_string_field(pairs, "build_id")};
        out.picture = raw.substr(line + 1);
        const int64_t age = now_sec - std::strtoll(find_string_field(pairs, "created").c_str(), nullptr, 10);
        if (valid_send_key(out.id) && !out.text.message.empty() && age <= kSavedBugMaxAge && age >= -kSavedBugMaxAge) {
            return true;
        }
    }
    std::error_code error;
    std::filesystem::remove(std::filesystem::u8path(path), error);
    return false;
}

// Who wrote a saved report. Empty for a guest.
std::string Client::bug_owner() const {
    if (!login_allowed_) {
        return ""; // the report goes without an account
    }
    const std::string user = token_user(connect_jwt_);
    return user.empty() ? "" : sha256_hex("bug:v1:" + game_uid() + ":" + user);
}

Result Client::save_bug_report(const CallInput& in) {
    if (in.web || native_ready_) {
        return fail("NOT_SUPPORTED", "only a game that sends its own reports keeps them for later");
    }
    const auto args = parse_top_level_object(in.args_json);
    const std::string message = trim(find_string_field(args, "message"));
    if (message.empty() || count_characters(message) > kMaxBugMessage) {
        return fail("BAD_REQUEST", "message is required (up to 4000 characters)");
    }
    auto value = [&](const char* name, const std::string& otherwise) {
        const std::string text = find_string_field(args, name);
        return text.empty() ? otherwise : text;
    };
    const std::string build = value("build_id", build_id_);
    const std::string owner = bug_owner();
    if (can_send_login() && owner.empty()) {
        return fail("NOT_SAVED", "the account of the player is not known"); // never send it as a guest's
    }
    if (game_uid().empty() || (owner.empty() && build.empty())) {
        return fail("BAD_REQUEST", login_allowed_
            ? "call configure_analytics with app_id and build_id, or sign in, before save_bug_report"
            : "call configure_analytics with app_id and build_id before save_bug_report");
    }
    const std::string given = value("report_id", "");
    const std::string id = valid_send_key(given) ? given : new_random_hex32();
    std::string type;
    std::string missing;
    const std::string shot = value("screenshot_path", "");
    const std::string picture = shot.empty() ? "" : read_picture(shot, 2 * 1024 * 1024, type, missing);
    const int64_t now_sec = current_unix_ms(in.now_ms) / 1000;

    std::string path;
    int waiting = 0;
    for (int slot = 0; slot < kSavedBugs; ++slot) {
        const std::string file = saved_bug_file(slot);
        SavedBug bug;
        if (!read_saved_bug(file, now_sec, bug)) {
            path = path.empty() ? file : path;
            continue;
        }
        if (bug.id == id) {
            path = file; // saved before: this copy takes its place
            --waiting;
        }
        ++waiting;
    }
    if (waiting >= kSavedBugs) {
        return fail("TOO_MANY_SAVED", "five reports wait already. Connect to send them");
    }
    const std::string text = "{\"id\":" + json_quote(id) + ",\"created\":\"" + std::to_string(now_sec) + "\",\"owner\":" + json_quote(owner) +
                             ",\"picture\":" + json_quote(type) + ",\"message\":" + json_quote(message) +
                             ",\"client_version\":" + json_quote(value("client_version", app_version_)) +
                             ",\"os\":" + json_quote(value("os", current_platform())) + ",\"arch\":" + json_quote(value("arch", "")) +
                             ",\"build_id\":" + json_quote(build) + ",\"log\":" + json_quote(log_end(value("log", ""))) + "}\n";
    std::error_code error;
    std::filesystem::create_directories(std::filesystem::u8path(resolved_storage_dir()), error);
    const std::filesystem::path part = std::filesystem::u8path(path + ".tmp");
    bool written = false;
    if (!path.empty()) {
        std::ofstream file(part, std::ios::binary | std::ios::trunc);
        file << text << picture;
        file.flush();
        written = file.good();
    }
    if (written) {
        std::filesystem::permissions(part, std::filesystem::perms::owner_read | std::filesystem::perms::owner_write, error);
        std::filesystem::rename(part, std::filesystem::u8path(path), error);
        written = !error;
    }
    if (!written) {
        std::filesystem::remove(part, error);
        return fail("NOT_SAVED", "the report could not be written");
    }
    return ok_data("{\"saved\":true,\"waiting\":" + std::to_string(waiting + 1) + ",\"report_id\":" + json_quote(id) +
                   ",\"screenshot_missing\":" + json_quote(missing) + "}");
}

Result Client::saved_bug_reports(const CallInput& in, bool clear) {
    int waiting = 0;
    for (int slot = 0; slot < kSavedBugs && !in.web; ++slot) {
        const std::string path = saved_bug_file(slot);
        SavedBug bug;
        if (clear && !path.empty()) {
            std::error_code error;
            std::filesystem::remove(std::filesystem::u8path(path), error);
        } else if (read_saved_bug(path, current_unix_ms(in.now_ms) / 1000, bug)) {
            ++waiting;
        }
    }
    return ok_data("{\"waiting\":" + std::to_string(waiting) + "}");
}

// Sends what waits, one after the other: the reports of the player who is signed in, and those of guests.
// It looks at the start, after a sign-in and after a report that arrived.
void Client::send_saved_bugs(int64_t now_ms) {
    if (resending_) {
        std::unique_lock<std::mutex> hold(resending_->lock);
        if (resending_->state == "sending") {
            return;
        }
        const std::string code = resending_->code;
        const bool sent = resending_->state == "sent";
        hold.unlock();
        const std::string path = saved_bug_file(resend_slot_);
        SavedBug bug;
        // Without a connection, all wait. After 401, 429 and 5xx this one waits. Any other answer is final.
        if (code == "NETWORK") {
            resend_slot_ = kSavedBugs;
        } else if ((sent || (!resending_->retryable && code != "http_401")) && read_saved_bug(path, now_ms / 1000, bug) && bug.id == resending_->id) {
            std::error_code error;
            std::filesystem::remove(std::filesystem::u8path(path), error);
        }
        resending_.reset();
        ++resend_slot_;
    }
    const std::string who = game_uid() + "\n" + connect_jwt_;
    if (who != resend_who_) {
        resend_who_ = who;
        resend_slot_ = 0;
    }
    if (native_ready_ || game_uid().empty()) {
        return;
    }
    for (; resend_slot_ < kSavedBugs; ++resend_slot_) {
        SavedBug bug;
        if (!read_saved_bug(saved_bug_file(resend_slot_), now_ms / 1000, bug) || (!bug.owner.empty() && bug.owner != bug_owner())) {
            continue; // it waits for the player who wrote it
        }
        auto report = std::make_shared<BugReport>();
        report->id = bug.id;
        resending_ = report;
        if (!http_(bug_request(bug.text, bug.picture, bug.type, bug.id, !bug.owner.empty()),
                   [report](const HttpResponse& response) { report->finish(response.status, response.body); })) {
            report->finish(0, "");
        }
        return;
    }
}

// ---- the picture for a report ----------------------------------------------------------------------

Result Client::bug_picture_call(const CallInput& in) {
    if (in.name == "take_bug_picture") {
        drop_picture();
        picture_state_ = can_take_picture_ ? "waiting" : "unavailable";
    } else if (in.name == "drop_bug_picture") {
        drop_picture();
        picture_state_ = "none";
    }
    return ok_data("{\"state\":" + json_quote(picture_state_) + ",\"path\":" + json_quote(picture_path_) +
                   ",\"width\":" + std::to_string(picture_width_) + ",\"height\":" + std::to_string(picture_height_) + "}");
}

void Client::drop_picture() {
    if (!picture_path_.empty()) {
        std::error_code error;
        std::filesystem::remove(std::filesystem::u8path(picture_path_), error);
    }
    picture_path_.clear();
    picture_width_ = picture_height_ = 0;
}

void Client::take_picture(const uint8_t* bgra, int width, int height) {
    if (!picture_wanted()) {
        return;
    }
    picture_state_ = "unavailable";
    int small_width = 0;
    int small_height = 0;
    const std::vector<uint8_t> rgb = shrink_picture(bgra, width, height, 1600, small_width, small_height);
    std::string jpeg;
    for (int quality = 80; quality >= 40; quality -= 20) {
        jpeg = encode_jpeg(rgb, small_width, small_height, quality);
        if (jpeg.size() <= 2 * 1024 * 1024) {
            break;
        }
    }
    if (jpeg.empty()) {
        return;
    }
    std::error_code error;
    const std::filesystem::path dir = std::filesystem::u8path(resolved_storage_dir());
    std::filesystem::create_directories(dir, error);
    const std::filesystem::path path = dir / ("bug-picture-" + new_random_hex32() + ".jpg");
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file << jpeg;
    file.close();
    if (!file) {
        std::filesystem::remove(path, error);
        return;
    }
    picture_path_ = path.u8string();
    picture_width_ = small_width;
    picture_height_ = small_height;
    picture_state_ = "ready";
}

// Sends one report: through the page in the browser, through the launcher when the library is ready,
// and otherwise to the service. The service takes it from a signed-in player, or from anybody with the
// game's app id and build id.
Result Client::report_bug(const CallInput& in, Host* host) {
    const auto args = parse_top_level_object(in.args_json);
    const std::string message = trim(find_string_field(args, "message"));
    if (message.empty() || count_characters(message) > kMaxBugMessage) {
        return fail("BAD_REQUEST", "message is required (up to 4000 characters)");
    }
    if (bug_) {
        std::lock_guard<std::mutex> hold(bug_->lock);
        if (bug_->state == "sending") {
            return fail("BUSY", "the last report is still being sent", true);
        }
    }
    const std::string log = log_end(find_string_field(args, "log"));
    std::string os = find_string_field(args, "os");
    if (os.empty()) {
        os = current_platform();
    }
    std::string build = find_string_field(args, "build_id");
    if (build.empty()) {
        build = build_id_;
    }
    std::string version = find_string_field(args, "client_version");
    if (version.empty()) {
        version = app_version_;
    }
    const std::string arch = find_string_field(args, "arch");
    const std::string shot = find_string_field(args, "screenshot_path");
    const std::string given = find_string_field(args, "report_id");

    auto report = std::make_shared<BugReport>();
    report->id = valid_send_key(given) ? given : new_random_hex32();
    auto answer = [&]() {
        {
            std::lock_guard<std::mutex> hold(report->lock);
            if (report->state == "failed") {
                return fail(report->code, report->message, report->retryable);
            }
        }
        return ok_data(report->json());
    };

    if (in.web) {
        std::string type;
        const std::string picture = shot.empty() ? "" : read_picture(shot, 2 * 1024 * 1024, type, report->missing);
        std::string body = "{\"message\":" + json_quote(message) + ",\"log\":" + json_quote(log) + ",\"engine\":\"defold\"" +
                           ",\"report_id\":" + json_quote(report->id) + ",\"build_id\":" + json_quote(build);
        if (!picture.empty()) {
            body += ",\"screenshot\":\"data:image/" + type + ";base64," + base64(picture) + "\"";
        }
        const int id = host->start_bug_report(body + "}");
        if (id == 0) {
            return fail("NO_HOST", "window.Blazium is not available");
        }
        bug_ = report;
        bug_call_ = id;
        return answer();
    }

    bug_call_ = 0;
    if (native_ready_) {
        bool files = false;
        const std::string text = native_bug_report(message, version, os, arch, log, build, shot, files);
        const Result sent = native_answer(text);
        // No answer means the library has no such function. standalone_unsupported means it runs without
        // the launcher. Nothing was sent then, so the service gets the report below.
        if (!text.empty() && (sent.ok || sent.code.find("standalone_unsupported") == std::string::npos)) {
            if (files) {
                report->missing = find_string_field(parse_top_level_object(text), "screenshot_missing");
            } else if (!shot.empty()) {
                report->missing = "this blazium_api library cannot send a picture";
            }
            report->finish(sent);
            bug_ = report;
            return answer();
        }
    }

    const bool signed_in = can_send_login() && !game_uid().empty();
    if (!signed_in && (game_uid().empty() || build.empty())) {
        return fail("BAD_REQUEST", login_allowed_
            ? "call configure_analytics with app_id and build_id, or sign in, before report_bug"
            : "call configure_analytics with app_id and build_id before report_bug");
    }
    std::string type;
    const std::string picture = shot.empty() ? "" : read_picture(shot, (signed_in ? 32 : 2) * 1024 * 1024, type, report->missing);

    // The running play session, so the developer can see its events next to the report.
    const std::string session = session_active_ && consent_ == ConsentState::Granted && is_hex32(session_id_) ? session_id_ : "";
    const HttpRequest request = bug_request({message, version, os, arch, log, build, session}, picture, type, report->id, signed_in);
    bug_ = report;
    if (http_) {
        if (!http_(request, [report](const HttpResponse& response) { report->finish(response.status, response.body); })) {
            report->finish(0, "");
        }
    } else {
        const HttpResponse response = send_(request);
        report->finish(response.status, response.status == 0 ? "" : response.body);
    }
    return answer();
}

Result Client::bug_report_result(Host* host) {
    if (!bug_) {
        return ok_data("{\"state\":\"none\",\"pending\":false}");
    }
    Result page;
    if (bug_call_ != 0 && host != nullptr && host->godot_result(bug_call_, page)) {
        bug_call_ = 0;
        bug_->finish(page);
    }
    {
        std::lock_guard<std::mutex> hold(bug_->lock);
        if (bug_->state == "sent" && bug_->id != resend_after_) {
            resend_after_ = bug_->id;
            resend_slot_ = 0; // there is a connection again
        }
    }
    return ok_data(bug_->json());
}

// ---- Scripted API ------------------------------------------------------------------------------------

// The answer to one request. A network thread writes it, update() takes it.
struct HttpAnswer {
    std::mutex lock;
    bool there = false;
    HttpResponse response;
};

// One call from its start until result() gave its answer to the game.
struct SapiCall {
    int id = 0;
    int page_id = 0;        // on HTML5 the page sends the call
    bool page_call = false; // a call of the page that is not for the Scripted API
    bool quiet = false;     // a call like track(), whose answer few games read
    bool lobby = false;     // step_lobby() gives the answer
    HttpRequest request;
    std::string game;
    bool anonymous = false;
    bool asked_again = false; // for a new token, after a 401
    int account = 0;
    int attempt = 0;
    int64_t next_try_ms = 0;
    bool asking_token = false;
    std::shared_ptr<HttpAnswer> answer; // while a request is on its way
    bool done = false;
    Result result;

    void finish(const Result& end) {
        result = end;
        done = true;
    }
};

namespace {

constexpr size_t kMaxSapiCalls = 32;
constexpr size_t kMaxSapiBody = 64 * 1024;
constexpr int kSapiRetries = 3;
constexpr int kSapiTimeoutSeconds = 15;
constexpr int64_t kMaxSapiWaitMs = 8000;

// Whether text is one JSON value. The answer of a script goes into the JSON for Lua, so it has to be checked.
struct JsonCheck {
    const std::string& text;
    size_t at = 0;

    void space() {
        while (at < text.size() && std::strchr(" \t\r\n", text[at]) != nullptr && text[at] != 0) {
            ++at;
        }
    }
    bool take(char c) {
        if (at < text.size() && text[at] == c) {
            ++at;
            return true;
        }
        return false;
    }
    bool digits() {
        const size_t start = at;
        while (at < text.size() && text[at] >= '0' && text[at] <= '9') {
            ++at;
        }
        return at > start;
    }
    bool string() {
        if (!take('"')) {
            return false;
        }
        while (at < text.size()) {
            const unsigned char c = static_cast<unsigned char>(text[at++]);
            if (c == '"') {
                return true;
            }
            if (c < 0x20) {
                return false;
            }
            if (c == '\\') {
                const char e = at < text.size() ? text[at++] : 0;
                if (e == 'u') {
                    for (int i = 0; i < 4; ++i, ++at) {
                        if (at >= text.size() || !std::isxdigit(static_cast<unsigned char>(text[at]))) {
                            return false;
                        }
                    }
                } else if (e == 0 || std::strchr("\"\\/bfnrt", e) == nullptr) {
                    return false;
                }
            }
        }
        return false;
    }
    bool number() {
        take('-');
        if (!take('0') && !digits()) {
            return false;
        }
        if (take('.') && !digits()) {
            return false;
        }
        if (take('e') || take('E')) {
            if (!take('+')) {
                take('-');
            }
            return digits();
        }
        return true;
    }
    bool value(int depth) {
        space();
        if (at >= text.size() || depth > 64) {
            return false;
        }
        bool good = false;
        const char c = text[at];
        if (c == '{' || c == '[') {
            const char end = c == '{' ? '}' : ']';
            ++at;
            space();
            good = take(end);
            while (!good) {
                if (c == '{') {
                    space();
                    if (!string()) {
                        return false;
                    }
                    space();
                    if (!take(':')) {
                        return false;
                    }
                }
                if (!value(depth + 1)) {
                    return false;
                }
                good = take(end);
                if (!good && !take(',')) {
                    return false;
                }
            }
        } else if (c == '"') {
            good = string();
        } else if (c == 't' || c == 'f' || c == 'n') {
            for (const char* word : {"true", "false", "null"}) {
                if (text.compare(at, std::strlen(word), word) == 0) {
                    at += std::strlen(word);
                    good = true;
                    break;
                }
            }
        } else {
            good = number();
        }
        space();
        return good;
    }
};

bool is_json(const std::string& text) {
    JsonCheck check{text};
    return check.value(0) && check.at == text.size();
}

std::string url_quote(const std::string& text) {
    std::string out;
    for (unsigned char c : text) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') {
            out += static_cast<char>(c);
        } else {
            char hex[4];
            std::snprintf(hex, sizeof(hex), "%%%02X", c);
            out += hex;
        }
    }
    return out;
}

// For a value in a header: short, visible ASCII.
bool header_word(const std::string& text) {
    if (text.empty() || text.size() > 64) {
        return false;
    }
    for (unsigned char c : text) {
        if (c <= 0x20 || c >= 0x7F) {
            return false;
        }
    }
    return true;
}

// The codes are those of the browser SDK, so a game needs one set of codes for all platforms.
Result sapi_error(int status, const std::string& body) {
    if (status == 0) {
        return fail("NETWORK", "the Scripted API could not be reached", true);
    }
    std::string error;
    find_raw_field(parse_top_level_object(body), "error", error);
    const auto detail = parse_top_level_object(error);
    std::string message = find_string_field(detail, "message");
    Result out = fail("BAD_REQUEST", message.empty() ? "the call was refused" : message);
    out.status = status;
    out.key = find_string_field(detail, "key");
    if (out.key.empty()) {
        out.key = "http_" + std::to_string(status);
    }
    const std::string parts = "_" + out.key + "_";
    if (parts.find("_off_") != std::string::npos || parts.find("_disabled_") != std::string::npos) {
        out.code = "FEATURE_OFF";
    } else if (status == 401 || status == 403) {
        out.code = "AUTH_REQUIRED";
    } else if (status == 429) {
        out.code = "RATE_LIMITED";
        out.retryable = true;
    } else if (status >= 500) {
        out.code = "SERVER_ERROR";
        out.retryable = true;
    }
    return out;
}

Result sapi_success(int id, int status, const std::string& body) {
    return ok_data("{\"pending\":false,\"id\":" + std::to_string(id) + ",\"status\":" + std::to_string(status) +
                   ",\"body\":" + (is_json(body) ? body : json_quote(body)) + "}");
}

} // namespace

void read_header(HttpResponse& response, const char* line, size_t size) {
    const std::string text(line ? line : "", line ? size : 0);
    const auto colon = text.find(':');
    if (colon == std::string::npos) {
        return;
    }
    const std::string name = to_lower(trim(text.substr(0, colon)));
    if (name != "retry-after" && name != "x-do-orig-status") {
        return;
    }
    // Retry-After can also be a date. Then the usual waiting time counts.
    const std::string value = trim(text.substr(colon + 1));
    char* end = nullptr;
    const double number = std::strtod(value.c_str(), &end);
    if (value.empty() || *end != 0 || !(number > 0 && number < 100000)) {
        return;
    }
    (name == "retry-after" ? response.retry_after_seconds : response.original_status) = static_cast<int>(std::ceil(number));
}

// Checks the arguments of the game and writes the request. The keys are those of the browser SDK's sapi.call.
Result Client::sapi_request(const std::string& args_json, SapiCall& call) const {
    const auto args = parse_top_level_object(args_json);
    const std::string logic = find_string_field(args, "logic");
    if (logic.empty() || logic.size() > 64 || logic.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-") != std::string::npos) {
        return fail("BAD_REQUEST", "logic names are lowercase letters, digits, _ and -");
    }
    call.game = find_string_field(args, "game_uid");
    if (call.game.empty()) {
        call.game = native_ready_ ? native_game_uid() : "";
    }
    if (call.game.empty()) {
        call.game = game_uid();
    }
    if (call.game.empty()) {
        return fail("BAD_REQUEST", "the game uid is unknown: call configure_analytics with app_id, or give game_uid");
    }
    HttpRequest& request = call.request;
    request.method = to_upper(find_string_field(args, "method"));
    if (request.method.empty()) {
        request.method = "POST";
    }
    if (request.method != "GET" && request.method != "POST" && request.method != "PUT" && request.method != "PATCH" && request.method != "DELETE") {
        return fail("BAD_REQUEST", "method must be GET, POST, PUT, PATCH or DELETE");
    }
    const bool with_body = request.method != "GET" && request.method != "DELETE";
    std::string raw_query;
    std::string raw_body;
    std::string action;
    const bool has_action = find_raw_field(args, "action", action) && action != "null";
    if (find_raw_field(args, "query", raw_query) && raw_query != "null" && raw_query[0] != '{') {
        return fail("BAD_REQUEST", "query must be a table with names");
    }
    if (find_raw_field(args, "body", raw_body) && raw_body != "null" && raw_body[0] != '{') {
        return fail("BAD_REQUEST", "body must be a table with names");
    }
    auto query = parse_top_level_object(raw_query);
    const auto body = parse_top_level_object(raw_body);
    if (!with_body && !body.empty()) {
        return fail("BAD_REQUEST", request.method + " sends no body, use query");
    }
    std::string unused;
    if (!with_body && has_action && !find_raw_field(query, "action", unused)) {
        query.emplace_back("action", action);
    }
    request.url = "https://sapi.blazium.online/v1/" + url_quote(call.game) + "/" + logic;
    char mark = '?';
    for (const auto& pair : query) {
        if (pair.second != "null") {
            request.url += mark + url_quote(pair.first) + "=" + url_quote(unquote_json_string(pair.second));
            mark = '&';
        }
    }
    if (with_body) {
        request.body = "{";
        for (const auto& pair : body) {
            if (!has_action || pair.first != "action") {
                request.body += (request.body.size() > 1 ? "," : "") + json_quote(pair.first) + ":" + pair.second;
            }
        }
        if (has_action) {
            request.body += (request.body.size() > 1 ? ",\"action\":" : "\"action\":") + action;
        }
        request.body += "}";
        if (request.body.size() > kMaxSapiBody) {
            Result large = fail("BAD_REQUEST", "the request body is larger than 64 KiB");
            large.key = "body_too_large";
            return large;
        }
        if (!is_json(request.body)) {
            return fail("BAD_REQUEST", "body is not valid JSON");
        }
    }
    std::string channel = to_lower(trim(find_string_field(args, "channel")));
    if (channel.empty()) {
        channel = "stable";
    }
    if (!header_word(channel)) {
        return fail("BAD_REQUEST", "this is not a channel name");
    }
    std::string build = trim(find_string_field(args, "build_id"));
    if (build.empty()) {
        build = build_id_;
    }
    request.headers["Content-Type"] = "application/json";
    request.headers["Accept"] = "application/json";
    request.headers["X-Blazium-Channel"] = channel;
    if (header_word(build)) {
        request.headers["X-Build-Id"] = build;
    }
    request.timeout_seconds = kSapiTimeoutSeconds;
    find_bool_field(args, "anonymous", call.anonymous);
    return ok_data("{}");
}

// Takes the answer of the page, when it is there.
void Client::ask_page(SapiCall& call, Host* host) {
    Result page;
    if (call.done || call.page_id == 0 || host == nullptr || !host->godot_result(call.page_id, page)) {
        return;
    }
    if (page.ok) {
        std::string data;
        find_raw_field(parse_top_level_object(page.data_json), "data", data);
        if (!call.page_call) {
            page = sapi_success(call.id, 200, data.empty() ? "null" : data);
        } else {
            // The fields of the page go next to id and pending, as in the answers on desktop and phones.
            std::string out = "{\"pending\":false,\"id\":" + std::to_string(call.id);
            if (!data.empty() && data[0] == '{') {
                for (const auto& pair : parse_top_level_object(data)) {
                    if (pair.first != "pending" && pair.first != "id") {
                        out += "," + json_quote(pair.first) + ":" + pair.second;
                    }
                }
            } else if (!data.empty()) {
                out += ",\"value\":" + data;
            }
            page = ok_data(out + "}");
        }
    }
    call.finish(page);
}

// A game that never asks for its answers must not fill the memory. First the answers go that few games read.
bool Client::room_for_call(Host* host) {
    if (sapi_calls_.size() < kMaxSapiCalls) {
        return true;
    }
    auto old = std::find_if(sapi_calls_.begin(), sapi_calls_.end(), [](const std::shared_ptr<SapiCall>& call) { return call->quiet; });
    if (old == sapi_calls_.end()) {
        for (const auto& call : sapi_calls_) {
            ask_page(*call, host);
        }
        old = std::find_if(sapi_calls_.begin(), sapi_calls_.end(), [](const std::shared_ptr<SapiCall>& call) { return call->done; });
    }
    if (old == sapi_calls_.end()) {
        return false;
    }
    if (!(*old)->done && (*old)->page_id != 0 && host != nullptr) {
        host->godot_drop((*old)->page_id);
    }
    sapi_calls_.erase(old);
    return true;
}

// The page answers every call later, so the game gets a number and asks for the answer with result().
Result Client::start_page_call(Host* host, const std::string& method, const std::string& params) {
    if (method.rfind("defoldConsent.", 0) == 0) {
        return host->godot_call(method, params); // answered by the extension itself, at once
    }
    static const std::set<std::string> read = {"analytics.getState", "analytics.flush", "analytics.configure", "analytics.setConsent",
                                               "analytics.resetInstallId", "analytics.deleteMyData"};
    const bool quiet = method.rfind("lifecycle.", 0) == 0 || (method.rfind("analytics.", 0) == 0 && read.count(method) == 0);
    const bool room = room_for_call(host);
    if (!room && !quiet) {
        return fail("BUSY", "32 calls are still waiting for an answer", true);
    }
    auto call = std::make_shared<SapiCall>();
    call->page_id = host->godot_start(method, params);
    if (call->page_id == 0) {
        return fail("NO_HOST", "window.Blazium is not available");
    }
    call->id = next_sapi_id_++;
    call->page_call = true;
    call->quiet = quiet;
    if (room) {
        sapi_calls_.push_back(call);
    } else {
        host->godot_drop(call->page_id); // an event goes out in any case
    }
    return ok_data("{\"pending\":true,\"id\":" + std::to_string(call->id) + "}");
}

Result Client::start_sapi(const CallInput& in, Host* host) {
    std::string args = trim(in.args_json);
    if (in.name == "get_public_config") {
        // The values marked public. The service takes the channel from the address here.
        const std::string channel = find_string_field(parse_top_level_object(args), "channel");
        const std::string game = find_string_field(parse_top_level_object(args), "game_uid");
        args = "{\"logic\":\"_config\",\"method\":\"GET\",\"anonymous\":true,\"query\":{\"channel\":" + json_quote(channel.empty() ? "stable" : to_lower(channel)) + "}";
        args += game.empty() ? "}" : ",\"game_uid\":" + json_quote(game) + "}";
    }
    const auto pairs = parse_top_level_object(args);
    std::string key;
    if (to_upper(find_string_field(pairs, "method")) != "GET") {
        // Each try of a write has the same key, so the service does it once.
        key = find_string_field(pairs, "idempotency_key");
        if (key.empty()) {
            key = new_idempotency_key();
        } else if (!valid_send_key(key)) {
            return fail("BAD_REQUEST", "idempotency_key takes 16 to 128 letters, digits and . _ : -");
        }
    }

    if (!room_for_call(host)) {
        return fail("BUSY", "32 calls are still waiting for an answer", true);
    }

    auto call = std::make_shared<SapiCall>();
    call->id = next_sapi_id_;
    if (in.web) {
        std::string params = "{";
        for (const auto& pair : pairs) {
            if (pair.first != "idempotency_key") {
                params += json_quote(pair.first) + ":" + pair.second + ",";
            }
        }
        params += "\"idempotency_key\":" + json_quote(key) + "}";
        call->page_id = host->godot_start("sapi.call", params);
        if (call->page_id == 0) {
            return fail("NO_HOST", "window.Blazium is not available");
        }
    } else {
        if (!http_) {
            return fail("not_supported", "this build cannot send Scripted API calls");
        }
        const Result good = sapi_request(args, *call);
        if (!good.ok) {
            return good;
        }
        if (!call->anonymous && !login_allowed_) {
            return fail("SERVER_NOT_CHECKED", kServerNotChecked);
        }
        if (!call->anonymous && !native_ready_ && connect_jwt_.empty()) {
            return fail("AUTH_REQUIRED", "nobody is signed in. A logic with auth = \"anonymous\" can be called with anonymous = true");
        }
        call->request.idempotency_key = key;
        call->account = account_;
        step_sapi(*call, current_unix_ms(in.now_ms));
        if (call->done && !call->result.ok) {
            return call->result; // nothing was sent
        }
    }
    ++next_sapi_id_;
    sapi_calls_.push_back(call);
    return ok_data("{\"pending\":true,\"id\":" + std::to_string(call->id) + (key.empty() ? "" : ",\"idempotency_key\":" + json_quote(key)) + "}");
}

// Takes an answer that arrived, then sends what is due: the call, a request for a token, or the next try.
void Client::step_sapi(SapiCall& call, int64_t now_ms) {
    if (call.done || call.page_id != 0 || call.lobby) {
        return;
    }
    if (call.answer) {
        HttpResponse response;
        {
            std::lock_guard<std::mutex> hold(call.answer->lock);
            if (!call.answer->there) {
                return;
            }
            response = std::move(call.answer->response);
        }
        call.answer.reset();
        const bool good = response.status >= 200 && response.status < 300;
        const bool was_token = call.asking_token;
        call.asking_token = false;
        if (was_token && good) {
            // A new sign-in in the meantime makes this the token of another player.
            const std::string token = field(response.body, "token");
            int64_t seconds = 0;
            std::string data;
            find_raw_field(parse_top_level_object(response.body), "data", data);
            find_int64_field(parse_top_level_object(data), "expires_in", seconds);
            if (token.empty()) {
                call.finish(fail("SERVER_ERROR", "the service gave no token", true));
                return;
            }
            if (call.account == account_) {
                tokens_.put("sapi " + call.game, token, seconds > 0 && seconds < 86400 ? static_cast<int>(seconds) : 600, now_ms);
            }
        } else if (good) {
            call.finish(sapi_success(call.id, response.status, response.body));
            return;
        } else if (response.too_large) {
            call.finish(fail("SERVER_ERROR", "the answer is larger than 1 MiB"));
            return;
        } else if (response.status == 401 && !was_token && !call.anonymous && !call.asked_again) {
            // The token ran out early or was revoked. Ask for a new one, once.
            call.asked_again = true;
            tokens_.forget();
            if (native_ready_) {
                native_forget_tokens();
            }
        } else {
            const SapiAttempt next = sapi_attempt(response.status, call.attempt, kSapiRetries, response.original_status);
            if (!next.retry) {
                call.finish(sapi_error(response.status, response.body));
                return;
            }
            ++call.attempt;
            const int64_t wait = response.retry_after_seconds > 0 ? int64_t{1000} * response.retry_after_seconds : next.delay_ms;
            call.next_try_ms = now_ms + std::min(wait, kMaxSapiWaitMs);
        }
    }
    // When the clock of the computer was set back, do not wait for the old time.
    if (now_ms < call.next_try_ms && call.next_try_ms - now_ms <= kMaxSapiWaitMs) {
        return;
    }

    HttpRequest request = call.request;
    if (!call.anonymous) {
        if (call.account != account_) {
            call.finish(fail("AUTH_REQUIRED", "the signed-in account changed while the call was waiting", true));
            return;
        }
        std::string token;
        if (native_ready_) {
            const Result given = native_token("sapi");
            if (!given.ok) {
                call.finish(given);
                return;
            }
            token = field(given.data_json, "token");
        } else if (!tokens_.get("sapi " + call.game, now_ms, token)) {
            for (const auto& other : sapi_calls_) {
                if (other.get() != &call && other->asking_token && other->account == call.account && other->game == call.game) {
                    return; // one token is enough for all of them
                }
            }
            // The login itself never goes to the Scripted API.
            request = HttpRequest();
            request.method = "POST";
            request.url = "https://api.blazium.online/api/v1/private/games/" + url_quote(call.game) + "/tokens";
            request.body = "{\"audience\":\"sapi\"}";
            request.headers["Content-Type"] = "application/json";
            request.headers["Accept"] = "application/json";
            request.timeout_seconds = kSapiTimeoutSeconds;
            token = connect_jwt_;
            call.asking_token = true;
        }
        if (token.empty()) {
            call.finish(fail("AUTH_REQUIRED", "there is no token for the Scripted API"));
            return;
        }
        request.authorization = "Bearer " + token;
    }
    request.attempt = call.attempt;
    auto answer = std::make_shared<HttpAnswer>();
    call.answer = answer;
    const bool started = http_ && http_(request, [answer](const HttpResponse& response) {
        std::lock_guard<std::mutex> hold(answer->lock);
        answer->response = response;
        answer->there = true;
    });
    if (!started) {
        call.answer.reset();
        call.finish(fail("NETWORK", "the request could not be started", true));
    }
}

// Gives out each answer once.
Result Client::sapi_result(const CallInput& in, Host* host) {
    int64_t id = 0;
    find_int64_field(parse_top_level_object(in.args_json), "id", id);
    for (auto it = sapi_calls_.begin(); it != sapi_calls_.end(); ++it) {
        SapiCall& call = **it;
        if (call.id != id) {
            continue;
        }
        ask_page(call, host);
        if (!call.done) {
            return ok_data("{\"pending\":true,\"id\":" + std::to_string(id) + "}");
        }
        const Result out = call.result;
        sapi_calls_.erase(it);
        return out;
    }
    return fail("BAD_REQUEST", "there is no call with this id, or its answer was already given");
}

// ---- Lobby --------------------------------------------------------------------------------------------

// Token, admission, socket, auth, then the first request. Open means that the lobby server knows the player.
struct LobbyLink {
    enum class Step { Token, Admit, Socket, Auth, Open };
    struct Waiting {
        std::string frame;
        std::string op;
        int64_t until_ms = 0;
        std::shared_ptr<SapiCall> call;
    };
    Step step = Step::Token;
    int account = 0;
    int64_t until_ms = 0; // for all steps before Open together
    std::string game;
    std::string op; // the first request
    std::string payload;
    std::string wanted; // the lobby to join
    std::shared_ptr<SapiCall> call;
    std::shared_ptr<HttpAnswer> answer;
    bool asked_again = false; // for a new token, after a 401
    std::string ticket;       // lets one connection in, once
    std::string auth_frame;
    std::string lobby_id;
    std::string peer_id;
    int next_id = 1;
    std::vector<Waiting> waiting;
    // Only ids, never chat text. A new connection starts with an empty list.
    std::vector<std::string> chat_frames;
};

namespace {

constexpr int64_t kLobbyWaitMs = 20000;
constexpr int kLobbyTimeoutSeconds = 10;

bool enters_lobby(const std::string& op) { return op == "create_lobby" || op == "join_lobby"; }

std::string first_characters(const std::string& text, size_t most) {
    size_t at = 0;
    while (at < text.size() && most > 0) {
        --most;
        ++at;
        while (at < text.size() && (static_cast<unsigned char>(text[at]) & 0xC0) == 0x80) {
            ++at;
        }
    }
    return text.substr(0, at);
}

// Moves the end of a wait when the clock of the computer was set back.
bool waited_too_long(int64_t& until_ms, int64_t now_ms) {
    until_ms = std::min(until_ms, now_ms + kLobbyWaitMs);
    return now_ms >= until_ms;
}

} // namespace

void Client::set_lobby_socket(LobbySocket* socket) {
    drop_lobby(fail("NETWORK", "the lobby connection was closed", true));
    lobby_socket_ = socket;
}

// Ends the connection and every call that waits for it. With a reason, the listener of the game hears about it.
void Client::drop_lobby(const Result& why, const std::string& reason) {
    if (!link_) {
        return;
    }
    const std::shared_ptr<LobbyLink> link = std::move(link_);
    link_.reset();
    if (lobby_socket_ != nullptr) {
        lobby_socket_->close();
    }
    if (link->call && !link->call->done) {
        link->call->finish(why);
    }
    for (const auto& waiting : link->waiting) {
        waiting.call->finish(why);
    }
    if (!reason.empty() && link->step == LobbyLink::Step::Open) {
        emit_later("lobby.closed", "{\"reason\":" + json_quote(reason) + ",\"lobby\":" + json_quote(link->lobby_id) + "}");
    }
}

// Gives back the id of the request, or "" when it could not be sent.
std::string Client::send_lobby(const std::string& op, const std::string& payload, int64_t now_ms) {
    Envelope envelope;
    envelope.id = std::to_string(link_->next_id++);
    envelope.ts = now_ms;
    envelope.layer = op == "game_action" ? "action" : op == "chat_lobby" ? "chat" : "data";
    envelope.op = op;
    envelope.lobby = link_->lobby_id;
    envelope.payload_json = payload;
    return lobby_socket_->send(encode_envelope(envelope)) ? envelope.id : "";
}

Result Client::start_lobby(const CallInput& in) {
    const int64_t now_ms = current_unix_ms(in.now_ms);
    const Result changed = fail("AUTH_REQUIRED", "the signed-in account changed", true);
    if (link_ && link_->account != account_) {
        drop_lobby(changed, "account_changed");
    }
    const bool open = link_ && link_->step == LobbyLink::Step::Open;
    if (in.name == "current_lobby_id") {
        return ok_data("{\"lobby_id\":" + json_quote(open ? link_->lobby_id : "") + "}");
    }
    if (in.name == "my_peer_id") {
        return ok_data("{\"peer_id\":" + json_quote(open ? link_->peer_id : "") + "}");
    }
    if (in.name == "is_open") {
        return ok_data(open ? "{\"open\":true}" : "{\"open\":false}");
    }
    if (in.name == "leave_lobby" || in.name == "forget_session") {
        if (open && in.name == "leave_lobby" && !link_->lobby_id.empty()) {
            send_lobby("leave_lobby", "{}", now_ms);
        }
        drop_lobby(fail("CANCELLED", "the game left the lobby"));
        return ok_data("{}");
    }

    if (!login_allowed_) {
        return fail("SERVER_NOT_CHECKED", kServerNotChecked);
    }

    const std::string args = trim(in.args_json);
    if (args.empty() || args[0] != '{' || !is_json(args)) {
        return fail("BAD_REQUEST", "the arguments must be a table with names");
    }
    const auto pairs = parse_top_level_object(args);
    const auto object = [&](const char* name) {
        std::string raw;
        return find_raw_field(pairs, name, raw) && raw[0] == '{' ? raw : std::string("{}");
    };
    const auto action = [&](const std::string& id, const std::string& params) {
        return "{\"action_id\":" + json_quote(id) + ",\"params\":" + params + "}";
    };

    std::string op = in.name;
    std::string payload = "{}";
    std::string wanted;
    std::string game = native_ready_ ? native_game_uid() : "";
    if (game.empty()) {
        game = game_uid();
    }
    if (op == "create_lobby" || op == "join_lobby") {
        payload = "{\"game_uid\":" + json_quote(game);
        if (op == "create_lobby") {
            const std::string type = find_string_field(pairs, "lobby_type");
            if (type.empty()) {
                return fail("BAD_REQUEST", "lobby_type is required");
            }
            payload += ",\"lobby_type\":" + json_quote(type);
        } else {
            wanted = find_string_field(pairs, "lobby_id");
            if (wanted.empty()) {
                return fail("BAD_REQUEST", "lobby_id is required");
            }
            payload += ",\"lobby_id\":" + json_quote(wanted);
        }
        for (const char* name : {"name", "max_players", "password", "tags"}) {
            std::string raw;
            if (find_raw_field(pairs, name, raw) && raw != "null") {
                payload += std::string(",\"") + name + "\":" + raw;
            }
        }
        payload += "}";
    } else if (op != "list_lobbies" && op != "subscribe_lobbies") {
        // Everything else needs a lobby. The answer of the server comes to the listener, as in the browser.
        if (!open || link_->lobby_id.empty()) {
            return fail("NO_LOBBY", "join a lobby first");
        }
        if (op == "send_action") {
            const std::string id = find_string_field(pairs, "action_id");
            if (id.empty()) {
                return fail("BAD_REQUEST", "action_id is required");
            }
            op = "game_action";
            payload = action(id, object("params"));
        } else if (op == "start_game") {
            op = "game_action";
            payload = action("start_game", object("params"));
        } else if (op == "set_ready") {
            bool ready = true;
            find_bool_field(pairs, "ready", ready);
            op = "game_action";
            payload = action("ready", ready ? "{\"ready\":true}" : "{\"ready\":false}");
        } else if (op == "kick") {
            op = "game_action";
            payload = action("kick", "{\"peer_id\":" + json_quote(find_string_field(pairs, "peer_id")) + "}");
        } else if (op == "send_chat") {
            op = "chat_lobby";
            payload = "{\"message\":" + json_quote(first_characters(find_string_field(pairs, "message"), 256)) + ",\"meta\":" + object("meta") + "}";
        } else if (op == "get_lobby_data") {
            std::string keys;
            if (!find_raw_field(pairs, "keys", keys) || keys[0] != '[') {
                keys = "[\"public_data\",\"tags\"]";
            }
            op = "get_data";
            payload = "{\"scope\":\"lobby\",\"lobby_id\":" + json_quote(link_->lobby_id) + ",\"keys\":" + keys + "}";
        } else {
            return fail("BAD_REQUEST", "unknown lobby action");
        }
        const std::string frame = send_lobby(op, payload, now_ms);
        if (frame.empty()) {
            return fail("NETWORK", "the lobby connection could not send", true);
        }
        if (op == "chat_lobby") {
            if (link_->chat_frames.size() >= 256) {
                link_->chat_frames.erase(link_->chat_frames.begin());
            }
            link_->chat_frames.push_back(frame);
        }
        return ok_data("{\"request_id\":" + json_quote(frame) + ",\"lobby\":" + json_quote(link_->lobby_id) + "}");
    }

    if (game.empty()) {
        return fail("BAD_REQUEST", "the game uid is unknown: call configure_analytics with app_id");
    }
    if (!native_ready_ && connect_jwt_.empty()) {
        return fail("AUTH_REQUIRED", "sign in to use lobbies");
    }
    if (link_ && !open) {
        return fail("BUSY", "the game already enters a lobby", true);
    }
    if (!room_for_call(nullptr)) {
        return fail("BUSY", "32 calls are still waiting for an answer", true);
    }
    auto call = std::make_shared<SapiCall>();
    call->id = next_sapi_id_++;
    call->lobby = true;
    sapi_calls_.push_back(call);
    const Result started = ok_data("{\"pending\":true,\"id\":" + std::to_string(call->id) + "}");
    if (open && !enters_lobby(op)) {
        const std::string frame = send_lobby(op, payload, now_ms);
        if (frame.empty()) {
            call->finish(fail("NETWORK", "the lobby connection could not send", true));
        } else {
            link_->waiting.push_back({frame, op, now_ms + kLobbyWaitMs, call});
        }
        return started;
    }
    // A ticket is for one lobby, so another lobby needs a new connection.
    drop_lobby(fail("CANCELLED", "the game entered another lobby"));
    link_ = std::make_shared<LobbyLink>();
    link_->account = account_;
    link_->until_ms = now_ms + kLobbyWaitMs;
    link_->game = game;
    link_->op = op;
    link_->payload = payload;
    link_->wanted = wanted;
    link_->call = call;
    ask_lobby_service(now_ms);
    return started;
}

// Asks for a token when there is none, else for the way in.
void Client::ask_lobby_service(int64_t now_ms) {
    std::string token;
    if (native_ready_) {
        const Result given = native_token("lobby");
        if (!given.ok) {
            drop_lobby(given);
            return;
        }
        token = field(given.data_json, "token");
    } else {
        tokens_.get("lobby " + link_->game, now_ms, token);
    }
    HttpRequest request;
    request.method = "POST";
    request.headers["Content-Type"] = "application/json";
    request.headers["Accept"] = "application/json";
    request.timeout_seconds = kLobbyTimeoutSeconds;
    const std::string service = "https://api.blazium.online/api/v1/private/";
    if (!token.empty()) {
        link_->step = LobbyLink::Step::Admit;
        request.url = service + "lobbies" + (link_->op == "create_lobby" ? "" : "/" + url_quote(link_->game) + "/join");
        request.body = "{\"game_uid\":" + json_quote(link_->game);
        if (link_->op == "create_lobby") {
            request.body += ",\"lobby_type\":" + json_quote(find_string_field(parse_top_level_object(link_->payload), "lobby_type"));
        } else if (!link_->wanted.empty()) {
            request.body += ",\"lobby_id\":" + json_quote(link_->wanted);
        }
        request.body += "}";
    } else if (native_ready_ || connect_jwt_.empty()) {
        drop_lobby(fail("AUTH_REQUIRED", "there is no token for the lobby"));
        return;
    } else {
        // The login itself never goes to the lobby.
        link_->step = LobbyLink::Step::Token;
        request.url = service + "games/" + url_quote(link_->game) + "/tokens";
        request.body = "{\"audience\":\"lobby\"}";
        token = connect_jwt_;
    }
    request.authorization = "Bearer " + token;
    auto answer = std::make_shared<HttpAnswer>();
    link_->answer = answer;
    const bool started = http_ && http_(request, [answer](const HttpResponse& response) {
        std::lock_guard<std::mutex> hold(answer->lock);
        answer->response = response;
        answer->there = true;
    });
    if (!started) {
        drop_lobby(fail("NETWORK", "the request could not be started", true));
    }
}

void Client::take_lobby_answer(int64_t now_ms) {
    HttpResponse response;
    {
        std::lock_guard<std::mutex> hold(link_->answer->lock);
        if (!link_->answer->there) {
            return;
        }
        response = std::move(link_->answer->response);
    }
    link_->answer.reset();
    const bool was_token = link_->step == LobbyLink::Step::Token;
    if (response.status == 401 && !was_token && !link_->asked_again) {
        // The token ran out early or was revoked. Ask for a new one, once.
        link_->asked_again = true;
        tokens_.forget();
        if (native_ready_) {
            native_forget_tokens();
        }
        ask_lobby_service(now_ms);
        return;
    }
    if (response.status < 200 || response.status >= 300) {
        drop_lobby(response.status == 0 ? fail("NETWORK", "the lobby could not be reached", true) : sapi_error(response.status, response.body));
        return;
    }
    const auto body = parse_top_level_object(response.body);
    std::string raw;
    const auto data = find_raw_field(body, "data", raw) && raw[0] == '{' ? parse_top_level_object(raw) : body;
    if (was_token) {
        const std::string token = find_string_field(data, "token");
        int64_t seconds = 0;
        find_int64_field(data, "expires_in", seconds);
        if (token.empty()) {
            drop_lobby(fail("SERVER_ERROR", "the service gave no token", true));
            return;
        }
        tokens_.put("lobby " + link_->game, token, seconds > 0 && seconds < 86400 ? static_cast<int>(seconds) : 600, now_ms);
        ask_lobby_service(now_ms);
        return;
    }
    link_->ticket = find_string_field(data, "ticket");
    if (link_->ticket.empty()) {
        drop_lobby(fail("SERVER_ERROR", "the lobby did not admit this player", true));
        return;
    }
    link_->step = LobbyLink::Step::Socket;
    if (!lobby_socket_->open("wss://lobby.blazium.online/")) {
        drop_lobby(fail("NETWORK", "the lobby connection could not be opened", true));
    }
}

void Client::step_lobby(int64_t now_ms) {
    if (!link_) {
        return;
    }
    if (link_->account != account_) {
        drop_lobby(fail("AUTH_REQUIRED", "the signed-in account changed", true), "account_changed");
        return;
    }
    const Result late = fail("NETWORK", "the lobby did not answer in time", true);
    if (link_->step != LobbyLink::Step::Open && waited_too_long(link_->until_ms, now_ms)) {
        drop_lobby(late);
        return;
    }
    if (link_->answer) {
        take_lobby_answer(now_ms);
    }
    SocketEvent event;
    // Not more than 256 messages in one frame of the game.
    for (int i = 0; i < 256 && link_ && link_->step >= LobbyLink::Step::Socket && lobby_socket_->next(event); ++i) {
        if (event.kind == SocketEvent::Closed) {
            drop_lobby(fail("NETWORK", "the lobby connection ended: " + event.text, true), "connection_lost");
        } else if (event.kind == SocketEvent::Text) {
            take_lobby_message(event.text, now_ms);
        } else if (link_->step == LobbyLink::Step::Socket) {
            link_->step = LobbyLink::Step::Auth;
            const std::string user = native_ready_ ? field(native_player().data_json, "user_id") : token_user(connect_jwt_);
            link_->auth_frame = send_lobby("auth", "{\"ticket\":" + json_quote(link_->ticket) + ",\"user_id\":" + json_quote(user) +
                                                       ",\"game_uid\":" + json_quote(link_->game) + "}", now_ms);
            link_->ticket.clear();
            if (link_->auth_frame.empty()) {
                drop_lobby(fail("NETWORK", "the lobby connection could not send", true));
            }
        }
    }
    if (!link_) {
        return;
    }
    for (size_t i = 0; i < link_->waiting.size();) {
        LobbyLink::Waiting& waiting = link_->waiting[i];
        if (!waited_too_long(waiting.until_ms, now_ms)) {
            ++i;
            continue;
        }
        if (enters_lobby(waiting.op)) {
            drop_lobby(late); // nobody knows whether the player is in the lobby
            return;
        }
        waiting.call->finish(late);
        link_->waiting.erase(link_->waiting.begin() + static_cast<std::ptrdiff_t>(i));
    }
}

void Client::take_lobby_message(const std::string& text, int64_t now_ms) {
    if (text.empty() || text[0] != '{' || !is_json(text)) {
        return;
    }
    const auto message = parse_top_level_object(text);
    const std::string op = find_string_field(message, "op");
    const std::string frame = find_string_field(message, "id");
    std::string raw = "{}";
    if (!find_raw_field(message, "payload", raw) || raw[0] != '{') {
        raw = "{}";
    }
    const auto payload = parse_top_level_object(raw);
    bool good = false;
    const bool reply = find_bool_field(message, "ok", good);
    Result refused;
    if (reply && !good) {
        std::string error;
        find_raw_field(message, "err", error);
        const auto detail = parse_top_level_object(error);
        const std::string code = find_string_field(detail, "code");
        const std::string why = find_string_field(detail, "msg");
        refused = fail(code.empty() ? "SERVER_ERROR" : code, why.empty() ? "the lobby refused the request" : why);
    }

    if (link_->step == LobbyLink::Step::Auth) {
        const bool answered = reply && frame == link_->auth_frame;
        if (answered && !good) {
            drop_lobby(refused);
            return;
        }
        if (!answered && op != "authorized") {
            return;
        }
        link_->peer_id = find_string_field(payload, "user_id");
        link_->step = LobbyLink::Step::Open;
        const std::string first = send_lobby(link_->op, link_->payload, now_ms);
        if (first.empty()) {
            drop_lobby(fail("NETWORK", "the lobby connection could not send", true));
            return;
        }
        link_->waiting.push_back({first, link_->op, now_ms + kLobbyWaitMs, link_->call});
        link_->call.reset();
        link_->payload.clear(); // may hold the password of the lobby
        return;
    }

    const std::string id = find_string_field(payload, "lobby_id");
    if ((op == "joined_lobby" || op == "lobby_created") && !id.empty()) {
        link_->lobby_id = id;
    }
    if (op == "authorized" && link_->peer_id.empty()) {
        link_->peer_id = find_string_field(payload, "user_id");
    }
    emit_later("lobby.message", text);
    if (reply) {
        auto& chats = link_->chat_frames;
        const auto chat = std::find(chats.begin(), chats.end(), frame);
        if (chat != chats.end()) {
            chats.erase(chat);
            if (!good && refused.code == "CHAT_REJECTED") {
                emit_later("lobby.chat_rejected", "{\"request_id\":" + json_quote(frame) +
                           ",\"code\":\"CHAT_REJECTED\",\"message\":" + json_quote(refused.message) + "}");
            }
            return;
        }
    }
    const auto found = std::find_if(link_->waiting.begin(), link_->waiting.end(), [&](const LobbyLink::Waiting& one) { return one.frame == frame; });
    if (!reply || found == link_->waiting.end()) {
        return;
    }
    const LobbyLink::Waiting waiting = *found;
    link_->waiting.erase(found);
    if (!good) {
        waiting.call->finish(refused);
        if (enters_lobby(waiting.op)) {
            drop_lobby(refused); // the ticket was for this one try
        }
        return;
    }
    if (enters_lobby(waiting.op)) {
        link_->lobby_id = !id.empty() ? id : !link_->wanted.empty() ? link_->wanted : link_->lobby_id;
    }
    std::string out = "{\"pending\":false,\"id\":" + std::to_string(waiting.call->id) + ",\"request_id\":" + json_quote(frame) +
                      ",\"lobby\":" + json_quote(link_->lobby_id);
    for (const auto& pair : payload) {
        if (pair.first != "pending" && pair.first != "id" && pair.first != "request_id" && pair.first != "lobby") {
            out += "," + json_quote(pair.first) + ":" + pair.second;
        }
    }
    waiting.call->finish(ok_data(out + "}"));
}

Result Client::call(const CallInput& in, Host* host) {
    const Spec* spec = find_spec(in.table, in.name);
    if (spec == nullptr) {
        return fail("BAD_REQUEST", "unknown method");
    }
    if (in.table == "games" && in.name == "report_bug") {
        if (in.web && (host == nullptr || !host->has_blazium())) {
            return fail("NO_HOST", "window.Blazium is not available");
        }
        return report_bug(in, host);
    }
    if (in.table == "games" && in.name == "bug_report_result") {
        return bug_report_result(host);
    }
    if (in.table == "games" && in.name == "save_bug_report") {
        return save_bug_report(in);
    }
    if (in.table == "games" && (in.name == "saved_bug_reports" || in.name == "clear_saved_bug_reports")) {
        return saved_bug_reports(in, in.name == "clear_saved_bug_reports");
    }
    if (in.table == "games" && (in.name == "take_bug_picture" || in.name == "bug_picture" || in.name == "drop_bug_picture")) {
        return bug_picture_call(in);
    }
    if (in.name == "result") {
        return sapi_result(in, host);
    }
    if (in.table == "sapi") {
        if (in.web && (host == nullptr || !host->has_blazium())) {
            return fail("NO_HOST", "window.Blazium is not available");
        }
        return start_sapi(in, host);
    }
    if (in.table == "lobby" && !in.web && lobby_socket_ != nullptr && http_) {
        return start_lobby(in);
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
        return start_page_call(host, method, field(in.args_json, "params").empty() ? "{}" : field(in.args_json, "params"));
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
            if (in.table == "games" && (in.name == "boot_ok" || in.name == "first_input" || in.name == "quit")) {
                const auto pairs = parse_top_level_object(in.args_json);
                std::ostringstream payload;
                payload << "{\"name\":" << json_quote(in.name);
                if (in.name == "boot_ok" || in.name == "first_input") {
                    int64_t ms = 0;
                    find_int64_field(pairs, "ms", ms);
                    ms = std::max<int64_t>(0, std::min<int64_t>(600000, ms));
                    payload << ",\"fields\":{\"ms\":" << ms << "}";
                }
                payload << "}";
                return start_page_call(host, "analytics.track", payload.str());
            }
            if (in.table == "games" && in.name == "record_standard_events") {
                const auto pairs = parse_top_level_object(in.args_json);
                std::string ev = to_lower(trim(find_string_field(pairs, "event")));
                if (ev.empty()) ev = to_lower(trim(find_string_field(pairs, "event_name")));
                if (ev.empty()) ev = "session_start";
                if (!is_standard_launch_milestone(ev)) {
                    return fail("BAD_REQUEST", "choose a launch event (session_start, boot_ok, first_input, session_end, quit)");
                }
                if (ev == "session_start") {
                    return start_page_call(host, "analytics.startSession", "{}");
                }
                if (ev == "session_end") {
                    int64_t secs = 0;
                    if (find_int64_field(pairs, "seconds", secs)) {
                        secs = std::max<int64_t>(0, std::min<int64_t>(86400, secs));
                        return start_page_call(host, "analytics.endSession", "{\"seconds\":" + std::to_string(secs) + "}");
                    }
                    return start_page_call(host, "analytics.endSession", "{}");
                }
                std::ostringstream payload;
                payload << "{\"name\":" << json_quote(ev);
                if (ev == "boot_ok" || ev == "first_input") {
                    int64_t ms = 0;
                    find_int64_field(pairs, "ms", ms);
                    ms = std::max<int64_t>(0, std::min<int64_t>(600000, ms));
                    payload << ",\"fields\":{\"ms\":" << ms << "}";
                }
                payload << "}";
                return start_page_call(host, "analytics.track", payload.str());
            }
            if (in.table == "games" && in.name == "record_standard_batch") {
                const auto pairs = parse_top_level_object(in.args_json);
                std::string arr_raw;
                if (!find_raw_field(pairs, "events", arr_raw)) {
                    return fail("BAD_REQUEST", "events array is required");
                }
                const auto items = split_json_array_items(arr_raw);
                if (items.empty() || items.size() > kMaxBatchEvents) {
                    return fail("BAD_REQUEST", "events must contain 1 to 100 launch events");
                }
                Result last = ok_data("{}");
                for (const auto& item : items) {
                    std::string ev;
                    int64_t ms = 0;
                    int64_t secs = 0;
                    bool has_secs = false;
                    if (item.size() >= 2 && item.front() == '"' && item.back() == '"') {
                        ev = to_lower(trim(unescape_json_string(item.substr(1, item.size() - 2))));
                    } else if (!item.empty() && item.front() == '{') {
                        const auto obj = parse_top_level_object(item);
                        ev = to_lower(trim(find_string_field(obj, "event")));
                        find_int64_field(obj, "ms", ms);
                        has_secs = find_int64_field(obj, "seconds", secs);
                    }
                    if (!is_standard_launch_milestone(ev)) {
                        return fail("BAD_REQUEST", "choose launch events only (session_start, boot_ok, first_input, session_end, quit)");
                    }
                    if (ev == "session_start") {
                        last = start_page_call(host, "analytics.startSession", "{}");
                    } else if (ev == "session_end") {
                        last = start_page_call(host, "analytics.endSession",
                                                has_secs ? ("{\"seconds\":" + std::to_string(std::max<int64_t>(0, std::min<int64_t>(86400, secs))) + "}") : "{}");
                    } else {
                        std::ostringstream payload;
                        payload << "{\"name\":" << json_quote(ev);
                        if (ev == "boot_ok" || ev == "first_input") {
                            payload << ",\"fields\":{\"ms\":" << std::max<int64_t>(0, std::min<int64_t>(600000, ms)) << "}";
                        }
                        payload << "}";
                        last = start_page_call(host, "analytics.track", payload.str());
                    }
                    if (!last.ok) {
                        return last;
                    }
                }
                return last;
            }
            const std::string method = spec->godot[0] ? spec->godot : field(in.args_json, "method");
            return start_page_call(host, method, in.args_json);
        }
        if (spec->web == WebPolicy::Token) {
            std::string audience = field(in.args_json, "audience");
            if (audience.empty()) {
                audience = "lobby";
            }
            if (!allowed_audience(audience)) {
                return fail("bad_audience", "audience must be sapi or lobby");
            }
            const std::string url = token_url(in.origin);
            if (url.empty()) {
                return fail("NO_HOST", "expected the HTTPS play page or Discord activity");
            }
            Result posted = host->post_token(url, audience);
            if (posted.ok) {
                const std::string token = field(posted.data_json, "token");
                const std::string expires = field(posted.data_json, "expires_in");
                if (!token.empty()) {
                    int seconds = 600;
                    if (!expires.empty()) {
                        char* end = nullptr;
                        const long parsed = std::strtol(expires.c_str(), &end, 10);
                        if (end != expires.c_str() && *end == 0 && parsed > 0 && parsed <= INT32_MAX) {
                            seconds = static_cast<int>(parsed);
                        }
                    }
                    tokens_.put(audience, token, seconds, in.now_ms);
                }
            }
            return posted;
        }
    } else if (is_analytics_method(in.table, in.name)) {
        return analytics_dispatch(in);
    } else if (spec->web == WebPolicy::Unsupported || spec->web == WebPolicy::Call || spec->web == WebPolicy::Token) {
        if (in.table == "lobby" && (in.name == "send_action" || in.name == "send_chat" || in.name == "set_ready" ||
                                    in.name == "kick" || in.name == "start_game" || in.name == "get_lobby_data")) {
            if (socket_ && !native_ready_ && !connect_jwt_.empty()) {
                return connect_lobby(in);
            }
            return fail("not_supported", "the lobby has no connection on desktop and phones yet, nothing was sent");
        }
        if (!native_ready_) {
            const std::string before = connect_jwt_;
            const Result connected = connect_dispatch(in);
            if (connect_jwt_ != before) {
                const std::string who = token_user(before);
                if (who.empty() || who != token_user(connect_jwt_)) {
                    ++account_; // a fresh session of the same player changes nothing
                }
                tokens_.forget();
            }
            if (connected.code != "unhandled") {
                return connected;
            }
        } else if (in.table == "games" && (in.name == "logout" || in.name == "start_login" || in.name == "restore_session" ||
                                           in.name == "restore_session_from" || in.name == "sign_in_with_steam_ticket")) {
            ++account_; // a call that waits must not go out for another player
        }
        const Result native = call_native(in, native_ready_);
        if (in.table == "games" && in.name == "init") {
            if (native.ok) {
                native_user_dir(resolved_storage_dir());
            }
            native_ready_ = native_ready_ || native.ok; // a second init is refused, but the first still holds
        } else if (in.table == "games" && in.name == "shutdown") {
            native_ready_ = false;
        }
        return native;
    }
    if (in.name == "forget_scoped_tokens" || in.name == "cancel_login") {
        tokens_.forget();
        if (!in.web && native_ready_) {
            return call_native(in, native_ready_);
        }
        if (in.name == "cancel_login" && !in.web) {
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
        return analytics_dispatch(in);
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

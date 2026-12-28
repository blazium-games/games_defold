// Copyright 2020-2026 The Defold Foundation
// Copyright 2014-2020 King
// Copyright 2009-2014 Ragnar Svensson, Christian Murray
// Licensed under the Defold License version 1.0 (the "License"); you may not use
// this file except in compliance with the License.
//
// You may obtain a copy of the License, together with FAQs at
// https://www.defold.com/license

#pragma once

#include "blazium_ws.hpp"

#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace blazium {

enum class WebPolicy {
    Local,
    Call,
    Token,
    Unsupported,
};

struct Spec {
    const char* table;
    const char* name;
    WebPolicy web;
    const char* godot;
};

struct Result {
    bool ok = false;
    std::string code;
    std::string message;
    bool retryable = false;
    std::string data_json = "{}";
    std::string key; // of a failed Scripted API call: the reason the service or the script gave
    int status = 0;  // of a failed Scripted API call: the HTTP status, 0 when there was no answer
    std::string json() const;
};

// Reads the answer of window.Blazium, with the page's own error code.
Result page_answer(const std::string& text);

struct Host {
    virtual ~Host() = default;
    virtual bool has_blazium() const = 0;
    virtual Result godot_call(const std::string& method, const std::string& params_json) = 0;
    virtual Result post_token(const std::string& url, const std::string& audience) = 0;
    // The page answers later. godot_start returns an id, or 0 when it cannot start the call.
    // godot_result returns false until the answer to that id is there, and gives it out once.
    virtual int godot_start(const std::string&, const std::string&) { return 0; }
    // Like godot_start for a bug report. The page keeps the play session and the player's choice, so it adds the session.
    virtual int start_bug_report(const std::string& params_json) { return godot_start("bugs.report", params_json); }
    virtual bool godot_result(int, Result&) { return false; }
    // Nobody will ask for this answer.
    virtual void godot_drop(int) {}
};

struct HttpResponse {
    int status = 0;
    std::string body;
    int retry_after_seconds = 0;
    // The status of the service when our host replaced its answer (x-do-orig-status). 0 otherwise.
    int original_status = 0;
    bool too_large = false; // the answer was over the limit, status is 0 then
};

// Takes the two headers above from one "Name: value" line.
void read_header(HttpResponse& response, const char* line, size_t size);

struct HttpRequest {
    std::string method;
    std::string url;
    std::string body;
    std::string idempotency_key;
    std::string authorization;
    std::map<std::string, std::string> headers;
    int attempt = 0;
    int timeout_seconds = 60;
};

using HttpSend = std::function<HttpResponse(const HttpRequest&)>;
// Starts a request and returns at once. The callback may run on another thread. False means the
// request was not started and the callback will not run.
using HttpStart = std::function<bool(const HttpRequest&, std::function<void(const HttpResponse&)>)>;
// A platform socket. Return false when this build cannot open one; the client then uses HTTPS.
using SocketSend = std::function<bool(const std::string& url, const std::string& protocols, const std::string& outbound, std::string& inbound)>;

// One connection to the lobby. open() returns at once and may work on another thread; next() gives out what happened,
// once. After close() nothing of the old connection comes any more, and open() may be called again.
class LobbySocket {
public:
    virtual ~LobbySocket() = default;
    virtual bool open(const std::string& url) = 0;
    virtual bool send(const std::string& text) = 0;
    virtual bool next(SocketEvent& out) = 0;
    virtual void close() = 0;
};

int spec_count();
const Spec& spec_at(int index);
const Spec* find_spec(const std::string& table, const std::string& name);
bool registry_complete();

std::string token_url(const std::string& origin);
bool allowed_audience(const std::string& audience);

class TokenCache {
public:
    void put(const std::string& audience, const std::string& token, int expires_in_seconds, int64_t now_ms);
    bool get(const std::string& audience, int64_t now_ms, std::string& token) const;
    void forget();
    int generation() const { return generation_; }

private:
    struct Entry {
        std::string audience;
        std::string token;
        int64_t until_ms = 0;
    };
    std::vector<Entry> entries_;
    int generation_ = 0;
};

struct SapiAttempt {
    bool send = false;
    bool retry = false;
    int delay_ms = 0;
};

// Our host sends a 504 in place of the service's 503 and names the 503 in a header. Any other answer of 500 or
// higher can come after the script changed something, so it is not sent again.
SapiAttempt sapi_attempt(int status, int attempt, int max_retries, int original_status = 0);
std::string new_idempotency_key();
std::string new_random_hex32();
std::string base64(const std::string& in);

struct Envelope {
    int v = 1;
    std::string id;
    int64_t ts = 0;
    std::string layer = "client";
    std::string op;
    std::string lobby;
    std::string payload_json = "{}";
};

std::string encode_envelope(const Envelope& envelope);
bool decode_envelope(const std::string& frame, Envelope& out);

class LobbySession {
public:
    explicit LobbySession(std::function<void(const std::string&)> send);
    void admit(const std::string& ticket, const std::string& lobby_id);
    std::string send_op(const std::string& op, const std::string& payload_json, int64_t now_ms);
    void on_frame(const std::string& frame);
    const std::string& ticket() const { return ticket_; }
    const std::string& lobby_id() const { return lobby_id_; }
    const std::vector<Envelope>& inbound() const { return inbound_; }

private:
    std::function<void(const std::string&)> send_;
    std::string ticket_;
    std::string lobby_id_;
    int next_id_ = 1;
    std::vector<Envelope> inbound_;
};

struct CallInput {
    std::string table;
    std::string name;
    std::string args_json = "{}";
    bool web = false;
    std::string origin;
    int64_t now_ms = 0;
};

enum class ConsentState {
    Unknown,
    Granted,
    Denied,
};

struct QueuedEvent {
    std::string event_id;
    std::string event_name;
    int64_t queued_at_sec = 0;
    int priority = 1;
    bool agreed = false; // the player agreed to a record of this play session
    std::string payload_json;
};

struct EventBatch;

// The last bug report. A network thread may finish it, so it has its own lock.
struct BugReport;

// One call that is answered later, from its start until the game took the answer.
struct SapiCall;

// The way into the lobby and the connection to it.
struct LobbyLink;

struct BugText {
    std::string message;
    std::string version;
    std::string os;
    std::string arch;
    std::string log;
    std::string build;
    std::string session; // only after a yes to usage events, and never in a saved report
};

// A report that waits for a connection.
struct SavedBug {
    std::string id;
    std::string owner; // "" for a guest
    std::string type;  // of the picture: png, jpeg or webp
    std::string picture;
    BugText text;
};

class Client {
public:
    explicit Client(HttpSend send = {});
    Result call(const CallInput& in, Host* host);
    TokenCache& tokens() { return tokens_; }
    LobbySession& lobby() { return lobby_; }
    void set_listener(std::function<void(const std::string&, const std::string&)> listener);
    void set_socket(SocketSend socket);
    void set_http(HttpStart http);
    // Not owned. nullptr: this platform has no connection to the lobby.
    void set_lobby_socket(LobbySocket* socket);
    // Gets one line for each event in test mode. The bool is true for a warning.
    void set_log(std::function<void(bool, const std::string&)> log);
    // A debug engine is what the Defold editor runs. Its events are tests, unless configure_analytics says otherwise.
    void set_debug_engine(bool debug);
    // false: nothing goes out that holds the login or a token of the player, because nobody checks who the server is.
    void set_login_allowed(bool allowed) { login_allowed_ = allowed; }
    void update(int64_t now_ms = 0);
    // The game closes normally. Ends the running session, so that the next start does not take it for a killed run.
    void close(int64_t now_ms = 0);
    // The engine can read its own picture. It calls take_picture after a frame when picture_wanted is true.
    void set_can_take_picture(bool can) { can_take_picture_ = can; }
    bool picture_wanted() const { return picture_state_ == "waiting"; }
    void take_picture(const uint8_t* bgra, int width, int height);
    void set_storage_dir(const std::string& dir);
    std::string storage_dir() const { return storage_dir_; }
    void emit(const std::string& event, const std::string& json);
    // Like emit, but the listener is called in the next update().
    void emit_later(const std::string& event, const std::string& json);
    static bool known_event(const std::string& event);

private:
    Result connect_dispatch(const CallInput& in);
    Result connect_lobby(const CallInput& in);
    Result start_lobby(const CallInput& in);
    void step_lobby(int64_t now_ms);
    void ask_lobby_service(int64_t now_ms);
    void take_lobby_answer(int64_t now_ms);
    void take_lobby_message(const std::string& text, int64_t now_ms);
    std::string send_lobby(const std::string& op, const std::string& payload, int64_t now_ms);
    void drop_lobby(const Result& why, const std::string& reason = "");
    Result analytics_dispatch(const CallInput& in);
    Result report_bug(const CallInput& in, Host* host);
    Result bug_report_result(Host* host);
    Result sapi_request(const std::string& args_json, SapiCall& call) const;
    Result start_sapi(const CallInput& in, Host* host);
    Result start_page_call(Host* host, const std::string& method, const std::string& params);
    void ask_page(SapiCall& call, Host* host);
    bool room_for_call(Host* host);
    void step_sapi(SapiCall& call, int64_t now_ms);
    Result sapi_result(const CallInput& in, Host* host);
    HttpRequest bug_request(const BugText& bug, const std::string& picture, const std::string& type, const std::string& id, bool signed_in) const;
    std::string saved_bug_file(int slot) const;
    bool read_saved_bug(const std::string& path, int64_t now_sec, SavedBug& out) const;
    std::string bug_owner() const;
    bool can_send_login() const { return login_allowed_ && !connect_jwt_.empty(); }
    Result save_bug_report(const CallInput& in);
    Result saved_bug_reports(const CallInput& in, bool clear);
    void send_saved_bugs(int64_t now_ms);
    Result bug_picture_call(const CallInput& in);
    void drop_picture();
    std::string game_uid() const { return connect_game_uid_.empty() ? app_id_ : connect_game_uid_; }
    void ensure_analytics_loaded(int64_t now_sec);
    void load_state_from_disk();
    void save_state_to_disk() const;
    void load_queue_from_disk(int64_t now_sec);
    void save_queue_to_disk() const;
    void prune_and_cap_queue(int64_t now_sec);
    std::string resolved_storage_dir() const;
    void new_session_id();
    std::string ensure_session_id();
    bool consent_allows_tracking() const;
    bool can_use_install_id() const;
    Result enqueue_analytics_event(const std::string& event_name,
                                   const std::vector<std::pair<std::string, std::string>>& typed_fields,
                                   const std::string& extra_object_json,
                                   int64_t now_sec,
                                   const std::string& override_session_id = "",
                                   int64_t override_client_time = 0);
    Result flush_analytics_queue(int64_t now_ms, bool force);
    HttpRequest next_batch(int64_t now_sec, std::vector<std::pair<std::string, std::string>>& events, bool alive = false) const;
    bool play_sessions_agreed() const;
    bool alive_due(int64_t now_ms) const;
    void send_batch(int64_t now_ms, bool alive);
    Result begin_session(int64_t now_sec);
    Result finish_session(int64_t seconds, int64_t now_sec);
    int64_t session_seconds(int64_t now_sec) const;
    void forget_session();
    void close_killed_run(int64_t now_sec);
    Result settle_batch(const std::vector<std::pair<std::string, std::string>>& events, const HttpResponse& resp, int64_t now_ms,
                        size_t& sent, size_t& rejected);
    void log_test_answer(const std::vector<std::pair<std::string, std::string>>& events, const HttpResponse& resp) const;
    void take_batch_answer(int64_t now_ms);
    std::string game_uid_for_events() const { return app_id_.empty() ? connect_game_uid_ : app_id_; }

    HttpSend send_;
    bool can_wait_ = false; // send_ is a real sender. Defold has none: a game must not stand still.
    HttpStart http_;
    std::vector<std::shared_ptr<SapiCall>> sapi_calls_;
    int next_sapi_id_ = 1;
    int account_ = 0; // counts sign-ins and sign-outs
    std::function<void(bool, const std::string&)> log_;
    std::shared_ptr<EventBatch> sending_;
    int64_t last_send_ms_ = 0;
    std::shared_ptr<BugReport> bug_;
    int bug_call_ = 0;
    std::shared_ptr<BugReport> resending_; // a saved report on its way
    int resend_slot_ = 0;
    std::string resend_who_;
    std::string resend_after_;
    bool can_take_picture_ = false;
    std::string picture_state_ = "none"; // none, waiting, ready or unavailable
    std::string picture_path_;
    int picture_width_ = 0;
    int picture_height_ = 0;
    bool native_ready_ = false;
    SocketSend socket_;
    LobbySocket* lobby_socket_ = nullptr;
    std::shared_ptr<LobbyLink> link_;
    std::deque<std::pair<std::string, std::string>> events_;
    TokenCache tokens_;
    LobbySession lobby_;
    std::function<void(const std::string&, const std::string&)> listener_;
    int epoch_ = 0;
    std::string device_uid_;
    std::string connect_cid_;
    std::string connect_secret_;
    bool login_allowed_ = true;
    std::string connect_jwt_;
    std::string connect_game_uid_;

    // Persistent analytics state & disk-backed queue.
    std::string storage_dir_;
    bool analytics_loaded_ = false;
    ConsentState consent_ = ConsentState::Unknown;
    bool require_consent_ = true;
    std::string app_id_;
    std::string build_id_;
    std::string app_version_;
    std::string engine_version_;
    std::string os_version_;
    std::string language_;
    std::string config_version_;
    std::string test_version_;
    std::string player_group_;
    std::string current_screen_;
    std::string endpoint_ = "https://api.blazium.online/api/v1/public/events";
    bool debug_build_ = false;
    bool editor_ = false;
    bool editor_test_ = false;
    std::string install_id_;
    std::string session_id_;
    bool session_active_ = false;
    int64_t session_started_sec_ = 0;
    int consent_text_ = 0;         // number of the text that the player said yes to, 0 when it is not known
    bool session_agreed_ = false;  // this session began after a yes to the text about play sessions
    bool session_stored_ = false;  // its start was stored, so its end belongs to it
    bool session_ended_ = false;   // the next session gets a new id
    bool closing_ = false;
    int64_t next_alive_ms_ = 0;
    int64_t session_seen_sec_ = 0; // when the state file last said that the session runs
    struct SavedSession {
        std::string id;
        std::string build_id;
        int64_t started_sec = 0;
        int64_t seen_sec = 0;
        bool agreed = false;
    } killed_run_;                 // a session that the last run of the game did not end
    int64_t total_playtime_seconds_ = 0;
    int64_t session_count_ = 0;
    std::map<std::string, int64_t> level_attempts_;
    std::map<std::string, std::string> global_fields_json_;
    std::vector<QueuedEvent> queue_;
    size_t max_queue_bytes_ = 5 * 1024 * 1024;
    size_t max_queue_events_ = 5000;
    int64_t max_queue_age_sec_ = 7 * 86400;
    size_t flush_threshold_ = 50;
    bool reporting_off_ = false; // the service said 4033, for this run of the game
    int retry_failures_ = 0;
    int64_t next_retry_ms_ = 0;
};

const char* const* event_names();
int event_count();

} // namespace blazium

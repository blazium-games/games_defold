// Copyright 2020-2026 The Defold Foundation
// Copyright 2014-2020 King
// Copyright 2009-2014 Ragnar Svensson, Christian Murray
// Licensed under the Defold License version 1.0 (the "License"); you may not use
// this file except in compliance with the License.
//
// You may obtain a copy of the License, together with FAQs at
// https://www.defold.com/license

#pragma once

#include <cstdint>
#include <functional>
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
    std::string json() const;
};

struct Host {
    virtual ~Host() = default;
    virtual bool has_blazium() const = 0;
    virtual Result godot_call(const std::string& method, const std::string& params_json) = 0;
    virtual Result post_token(const std::string& url, const std::string& audience) = 0;
};

struct HttpResponse {
    int status = 0;
    std::string body;
};

struct HttpRequest {
    std::string method;
    std::string url;
    std::string body;
    std::string idempotency_key;
    std::string authorization;
    int attempt = 0;
};

using HttpSend = std::function<HttpResponse(const HttpRequest&)>;
// A platform socket. Return false when this build cannot open one; the client then uses HTTPS.
using SocketSend = std::function<bool(const std::string& url, const std::string& protocols, const std::string& outbound, std::string& inbound)>;

int spec_count();
const Spec& spec_at(int index);
const Spec* find_spec(const std::string& table, const std::string& name);
bool registry_complete();

std::string token_url(const std::string& origin, const std::string& discord_app_id);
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

SapiAttempt sapi_attempt(int status, int attempt, int max_retries);
std::string new_idempotency_key();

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
    std::string discord_app_id;
    int64_t now_ms = 0;
};

class Client {
public:
    explicit Client(HttpSend send = {});
    Result call(const CallInput& in, Host* host);
    TokenCache& tokens() { return tokens_; }
    LobbySession& lobby() { return lobby_; }
    void set_listener(std::function<void(const std::string&, const std::string&)> listener);
    void set_socket(SocketSend socket);
    void emit(const std::string& event, const std::string& json);
    static bool known_event(const std::string& event);

private:
    Result connect_dispatch(const CallInput& in);
    Result connect_lobby(const CallInput& in);
    HttpSend send_;
    SocketSend socket_;
    TokenCache tokens_;
    LobbySession lobby_;
    std::function<void(const std::string&, const std::string&)> listener_;
    int epoch_ = 0;
    std::string device_uid_;
    std::string connect_cid_;
    std::string connect_secret_;
    std::string connect_jwt_;
    std::string connect_game_uid_;
};

const char* const* event_names();
int event_count();

} // namespace blazium

// The lobby on desktop and phones: the WebSocket frames, and the way from the login to a message.
#include "core/blazium_api.hpp"

#include <cstdlib>
#include <deque>
#include <functional>
#include <iostream>
#include <string>
#include <vector>

namespace {

const std::string kGame = "11111111-1111-4111-8111-111111111111";
const std::string kService = "https://api.blazium.online/api/v1/private/";
constexpr int64_t kStart = 1700000000000LL;
int g_failures = 0;

void expect(bool condition, const std::string& message) {
    if (!condition) {
        std::cerr << "FAIL " << message << "\n";
        ++g_failures;
    }
}

bool has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

// ---- Frames ----

const std::string kKey = "dGhlIHNhbXBsZSBub25jZQ=="; // the example of RFC 6455
const std::string kHello = "HTTP/1.1 101 Switching Protocols\r\nUpgrade: WebSocket\r\nConnection: keep-alive, Upgrade\r\n"
                           "Sec-WebSocket-Accept: s3pPLMBiTxaQ9kYGzzhZRbK+xOo=\r\n\r\n";

std::string server_frame(int first, const std::string& data) {
    std::string out(1, static_cast<char>(first));
    if (data.size() < 126) {
        out += static_cast<char>(data.size());
    } else if (data.size() <= 0xffff) {
        out += static_cast<char>(126);
        out += static_cast<char>(data.size() >> 8);
        out += static_cast<char>(data.size() & 0xff);
    } else {
        out += static_cast<char>(127);
        for (int i = 56; i >= 0; i -= 8) {
            out += static_cast<char>(static_cast<uint64_t>(data.size()) >> i & 0xff);
        }
    }
    return out + data;
}

struct ClientFrame {
    int first = 0;
    bool masked = false;
    std::string data;
};

ClientFrame client_frame(const std::string& bytes) {
    ClientFrame out;
    if (bytes.size() < 6) {
        return out;
    }
    out.first = static_cast<unsigned char>(bytes[0]);
    out.masked = (bytes[1] & 0x80) != 0;
    size_t size = static_cast<unsigned char>(bytes[1]) & 0x7f;
    size_t at = 2;
    if (size >= 126) {
        const size_t more = size == 126 ? 2 : 8;
        size = 0;
        for (size_t i = 0; i < more; ++i) {
            size = size << 8 | static_cast<unsigned char>(bytes[at++]);
        }
    }
    const std::string mask = bytes.substr(at, 4);
    out.data = bytes.substr(at + 4);
    expect(out.data.size() == size, "the length in the frame is right");
    for (size_t i = 0; i < out.data.size(); ++i) {
        out.data[i] = static_cast<char>(out.data[i] ^ mask[i % 4]);
    }
    return out;
}

void feed(blazium::WebSocket& socket, const std::string& bytes) { socket.feed(bytes.data(), bytes.size()); }

// An open connection with nothing left to read.
blazium::WebSocket opened() {
    blazium::WebSocket socket("lobby.example", "/", kKey);
    socket.take_output();
    feed(socket, kHello);
    blazium::SocketEvent event;
    expect(socket.next(event) && event.kind == blazium::SocketEvent::Opened && socket.open(), "the handshake opens it");
    return socket;
}

void frames() {
    expect(blazium::ws_accept(kKey) == "s3pPLMBiTxaQ9kYGzzhZRbK+xOo=", "the example of the RFC");
    blazium::WebSocket fresh("lobby.example", "/");
    const std::string hello = fresh.take_output();
    expect(hello.rfind("GET / HTTP/1.1\r\nHost: lobby.example\r\n", 0) == 0 && has(hello, "Sec-WebSocket-Version: 13\r\n") &&
               hello.substr(hello.size() - 4) == "\r\n\r\n", "the request");
    expect(blazium::WebSocket("a", "/").take_output() != blazium::WebSocket("a", "/").take_output(), "every connection has its own key");
    expect(!fresh.send("too early"), "nothing goes out before the handshake");

    for (size_t size : {size_t(5), size_t(125), size_t(126), size_t(65535), size_t(65536)}) {
        blazium::WebSocket socket = opened();
        const std::string text(size, 'x');
        expect(socket.send(text), "send");
        const std::string bytes = socket.take_output();
        const ClientFrame sent = client_frame(bytes);
        expect(sent.first == 0x81 && sent.masked && sent.data == text, "a masked text of " + std::to_string(size));
        feed(socket, server_frame(0x81, text));
        blazium::SocketEvent event;
        expect(socket.next(event) && event.kind == blazium::SocketEvent::Text && event.text == text, "and one back");
    }
    {
        blazium::WebSocket socket = opened();
        expect(!socket.send(std::string(1024 * 1024 + 1, 'x')) && !socket.send("\xff"), "no huge and no broken text");
        socket.send("a");
        const std::string one = socket.take_output();
        socket.send("a");
        expect(one != socket.take_output(), "a new mask each time");
    }
    {
        // Byte by byte, a message in three parts with a ping between them.
        blazium::WebSocket socket("lobby.example", "/", kKey);
        socket.take_output();
        for (char c : kHello + server_frame(0x01, "Gr\xc3") + server_frame(0x89, "p") + server_frame(0x00, "\xbc\xc3") + server_frame(0x80, "\x9f") + server_frame(0x8a, "")) {
            socket.feed(&c, 1);
        }
        blazium::SocketEvent event;
        socket.next(event);
        expect(socket.next(event) && event.text == "Gr\xc3\xbc\xc3\x9f" && !socket.next(event) && socket.open(), "one message");
        const ClientFrame pong = client_frame(socket.take_output());
        expect(pong.first == 0x8a && pong.data == "p", "a ping is answered");
        socket.ping();
        expect(client_frame(socket.take_output()).first == 0x89, "and we can ask too");
    }
    const struct {
        const char* name;
        std::string bytes;
        int code;
    } wrong[] = {{"a masked frame", std::string("\x81\x81\0\0\0\0a", 7), 1002},
                 {"a reserved bit", server_frame(0xc1, "a"), 1002},
                 {"an unknown kind", server_frame(0x83, "a"), 1002},
                 {"a ping in parts", server_frame(0x09, "a"), 1002},
                 {"a long ping", server_frame(0x89, std::string(126, 'a')), 1002},
                 {"a part without a start", server_frame(0x80, "a"), 1002},
                 {"a start inside a message", server_frame(0x01, "a") + server_frame(0x81, "b"), 1002},
                 {"a goodbye of one byte", server_frame(0x88, "a"), 1002},
                 {"bytes instead of text", server_frame(0x82, "a"), 1003},
                 {"broken text", server_frame(0x81, "\xed\xa0\x80"), 1007},
                 {"cut text", server_frame(0x81, "\xc3"), 1007},
                 {"a huge message", std::string("\x81\x7f\xff\xff\xff\xff\xff\xff\xff\xff", 10), 1009}};
    for (const auto& test : wrong) {
        blazium::WebSocket socket = opened();
        feed(socket, test.bytes);
        blazium::SocketEvent event;
        expect(socket.next(event) && event.kind == blazium::SocketEvent::Closed && socket.finished() && !socket.next(event), std::string(test.name) + " ends it");
        const ClientFrame bye = client_frame(socket.take_output());
        expect(bye.first == 0x88 && bye.data == std::string{static_cast<char>(test.code >> 8), static_cast<char>(test.code & 0xff)}, std::string(test.name) + " has its number");
        expect(!socket.send("a"), "nothing goes out afterwards");
    }
    {
        blazium::WebSocket socket = opened();
        std::string big;
        for (int i = 0; i < 5; ++i) {
            big += server_frame(i == 0 ? 0x01 : 0x00, std::string(256 * 1024, 'x'));
        }
        feed(socket, big);
        expect(socket.finished(), "parts may not grow over 1 MiB either");
    }
    {
        blazium::WebSocket socket = opened();
        feed(socket, server_frame(0x81, "last") + server_frame(0x88, "\x03\xe9" "bye") + server_frame(0x81, "late"));
        blazium::SocketEvent event;
        expect(socket.next(event) && event.text == "last" && socket.next(event) && event.kind == blazium::SocketEvent::Closed && !socket.next(event), "the server says goodbye");
        expect(client_frame(socket.take_output()).data == "\x03\xe9", "and hears it back");
    }
    {
        blazium::WebSocket socket = opened();
        socket.close();
        expect(client_frame(socket.take_output()).data == "\x03\xe8" && socket.finished(), "we say goodbye");
        blazium::WebSocket gone = opened();
        gone.lost();
        expect(gone.finished() && gone.take_output().empty(), "a lost connection");
    }
    const std::string key_line = "Sec-WebSocket-Accept: s3pPLMBiTxaQ9kYGzzhZRbK+xOo=\r\n";
    for (const std::string& text : {std::string("HTTP/1.1 403 Forbidden\r\n\r\n"), std::string("HTTP/1.1 200 OK\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n") + key_line + "\r\n",
                                    std::string("HTTP/1.1 101 X\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: wrong\r\n\r\n"),
                                    "HTTP/1.1 101 X\r\nConnection: Upgrade\r\n" + key_line + "\r\n",
                                    "HTTP/1.1 101 X\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Extensions: permessage-deflate\r\n" + key_line + "\r\n",
                                    std::string(20000, 'x')}) {
        blazium::WebSocket socket("lobby.example", "/", kKey);
        socket.take_output();
        feed(socket, text);
        expect(socket.finished() && socket.take_output().empty(), "no connection after: " + text.substr(0, 60));
    }
}

// ---- Lobby ----

struct Pipe : blazium::LobbySocket {
    std::vector<std::string> urls;
    std::vector<std::string> sent;
    std::deque<blazium::SocketEvent> events;
    bool works = true;
    bool up = false;
    int closed = 0;
    bool open(const std::string& url) override {
        urls.push_back(url);
        up = works;
        return works;
    }
    bool send(const std::string& text) override {
        if (up) {
            sent.push_back(text);
        }
        return up;
    }
    bool next(blazium::SocketEvent& out) override {
        if (events.empty()) {
            return false;
        }
        out = events.front();
        events.pop_front();
        return true;
    }
    void close() override {
        ++closed;
        up = false;
        events.clear();
    }
};

struct Game {
    Pipe pipe;
    blazium::Client client;
    std::vector<blazium::HttpRequest> asked;
    std::vector<std::function<void(const blazium::HttpResponse&)>> waiting;
    std::vector<std::string> heard;
    int64_t now = kStart;

    explicit Game(const std::string& login = "login-1") {
        client.set_http([this](const blazium::HttpRequest& request, std::function<void(const blazium::HttpResponse&)> done) {
            asked.push_back(request);
            waiting.push_back(std::move(done));
            return true;
        });
        client.set_lobby_socket(&pipe);
        client.set_listener([this](const std::string& event, const std::string& json) { heard.push_back(event + " " + json); });
        if (!login.empty()) {
            call("games", "restore_session", "{\"token\":\"" + login + "\",\"game_uid\":\"" + kGame + "\"}");
        }
        asked.clear();
        waiting.clear();
    }
    blazium::Result call(const char* table, const char* name, const std::string& args = "{}") {
        blazium::CallInput in;
        in.table = table;
        in.name = name;
        in.args_json = args;
        in.now_ms = now;
        return client.call(in, nullptr);
    }
    blazium::Result lobby(const char* name, const std::string& args = "{}") { return call("lobby", name, args); }
    blazium::Result result(int id = 1) { return lobby("result", "{\"id\":" + std::to_string(id) + "}"); }
    void service(int status, const std::string& body) {
        blazium::HttpResponse response;
        response.status = status;
        response.body = body;
        waiting.back()(response);
        client.update(now);
    }
    void server(const std::string& text) {
        blazium::SocketEvent event;
        event.kind = blazium::SocketEvent::Text;
        event.text = text;
        pipe.events.push_back(event);
        client.update(now);
    }
    void event(blazium::SocketEvent::Kind kind) {
        blazium::SocketEvent event;
        event.kind = kind;
        pipe.events.push_back(event);
        client.update(now);
    }
    void token() { service(200, "{\"data\":{\"token\":\"scoped\",\"expires_in\":600}}"); }
    void admit() { service(202, "{\"data\":{\"ticket\":\"ticket-1\",\"lobby_id\":\"L1\"}}"); }
    // From a started call to a lobby server that knows the player.
    void enter() {
        token();
        admit();
        event(blazium::SocketEvent::Opened);
        server("{\"id\":\"1\",\"ok\":true,\"payload\":{\"op\":\"authorized\",\"user_id\":\"peer-1\"}}");
    }
    void create() {
        lobby("create_lobby", "{\"lobby_type\":\"relay\"}");
        enter();
        server("{\"id\":\"2\",\"ok\":true,\"payload\":{\"lobby_id\":\"L1\",\"peers\":[\"peer-1\"]}}");
        expect(result().ok, "created");
        heard.clear();
    }
};

void chat_refusal() {
    Game game;
    game.create();
    game.lobby("send_chat", "{\"message\":\"hi\"}");
    game.lobby("send_chat", "{\"message\":\"again\"}");
    const std::string denial = R"({"id":"3","ok":false,"err":{"code":"CHAT_REJECTED","msg":"no \"chat\""},"payload":null})";
    game.server(R"({"id":"4","ok":false,"err":{"code":"BUSY"}})");
    game.server(denial);
    expect(game.heard.size() == 3 && game.heard[1] == "lobby.message " + denial &&
               game.heard[2] == R"(lobby.chat_rejected {"request_id":"3","code":"CHAT_REJECTED","message":"no \"chat\""})",
           "one chat refusal in addition to the raw reply");
    game.server(denial);
    game.lobby("set_ready");
    game.server(R"({"id":"5","ok":false,"err":{"code":"CHAT_REJECTED"}})");
    game.lobby("send_chat", "{\"message\":\"hello\"}");
    game.server(R"({"id":"6","ok":true})");
    game.server(R"({"id":"6","ok":false,"err":{"code":"CHAT_REJECTED"}})");
    expect(game.heard.size() == 7, "duplicates, non-chat replies and successes only deliver the raw message");
    expect(game.pipe.up && game.lobby("is_open").data_json == "{\"open\":true}", "chat refusal keeps the lobby open");
}

void into_a_lobby() {
    Game game;
    expect(game.lobby("is_open").data_json == "{\"open\":false}", "closed at first");
    expect(game.lobby("send_action", "{\"action_id\":\"move\"}").code == "NO_LOBBY", "no action without a lobby");
    expect(game.lobby("create_lobby").code == "BAD_REQUEST" && game.lobby("join_lobby").code == "BAD_REQUEST" &&
               game.lobby("create_lobby", "{\"lobby_type\":\"relay\",\"tags\":[}").code == "BAD_REQUEST" && game.asked.empty(), "wrong arguments send nothing");

    const blazium::Result started = game.lobby("create_lobby", "{\"lobby_type\":\"relay\",\"name\":\"A \\\"b\\\"\",\"max_players\":4,\"password\":\"pw\",\"tags\":{\"mode\":\"fast\"},\"other\":1}");
    expect(started.data_json == "{\"pending\":true,\"id\":1}", "returns at once");
    expect(game.asked.size() == 1 && game.asked[0].url == kService + "games/" + kGame + "/tokens" && game.asked[0].body == "{\"audience\":\"lobby\"}" &&
               game.asked[0].authorization == "Bearer login-1", "the login only buys a token");
    expect(game.lobby("join_lobby", "{\"lobby_id\":\"L2\"}").code == "BUSY", "one way in at a time");
    game.token();
    expect(game.asked.size() == 2 && game.asked[1].url == kService + "lobbies" && game.asked[1].authorization == "Bearer scoped" &&
               game.asked[1].body == "{\"game_uid\":\"" + kGame + "\",\"lobby_type\":\"relay\"}", "the way in");
    expect(game.pipe.urls.empty(), "no connection without a ticket");
    game.admit();
    expect(game.pipe.urls.size() == 1 && game.pipe.urls[0] == "wss://lobby.blazium.online/" && game.pipe.sent.empty(), "the address has no ticket in it");
    game.event(blazium::SocketEvent::Opened);
    expect(game.pipe.sent.size() == 1 && has(game.pipe.sent[0], "\"v\":1,\"id\":\"1\",") && has(game.pipe.sent[0], "\"layer\":\"data\",\"op\":\"auth\",\"lobby\":\"\"") &&
               has(game.pipe.sent[0], "\"ticket\":\"ticket-1\"") && !has(game.pipe.sent[0], "login-1") && !has(game.pipe.sent[0], "scoped"), "first the ticket, never the login");
    game.server("{\"id\":\"1\",\"ok\":true,\"payload\":{\"op\":\"authorized\",\"user_id\":\"peer-1\"}}");
    expect(game.heard.empty(), "the answer to the ticket is not for the game");
    expect(game.pipe.sent.size() == 2 && has(game.pipe.sent[1], "\"op\":\"create_lobby\"") &&
               has(game.pipe.sent[1], "\"payload\":{\"game_uid\":\"" + kGame + "\",\"lobby_type\":\"relay\",\"name\":\"A \\\"b\\\"\",\"max_players\":4,\"password\":\"pw\",\"tags\":{\"mode\":\"fast\"}}"), "then the lobby");
    expect(has(game.result().data_json, "\"pending\":true"), "pending until the server answers");
    const std::string made = "{\"id\":\"2\",\"ok\":true,\"payload\":{\"lobby_id\":\"L9\",\"id\":7,\"peers\":[\"peer-1\"]}}";
    game.server(made);
    expect(game.result().data_json == "{\"pending\":false,\"id\":1,\"request_id\":\"2\",\"lobby\":\"L9\",\"lobby_id\":\"L9\",\"peers\":[\"peer-1\"]}", "the answer of the server");
    expect(game.heard.size() == 1 && game.heard[0] == "lobby.message " + made, "the listener gets it too, as in the browser");
    expect(game.lobby("current_lobby_id").data_json == "{\"lobby_id\":\"L9\"}" && game.lobby("my_peer_id").data_json == "{\"peer_id\":\"peer-1\"}" &&
               game.lobby("is_open").data_json == "{\"open\":true}", "who and where");

    // The same requests as the page sends.
    const struct {
        const char* name;
        std::string args;
        std::string sent;
    } cases[] = {
        {"send_action", "{\"action_id\":\"move\",\"params\":{\"x\":1}}", "\"layer\":\"action\",\"op\":\"game_action\",\"lobby\":\"L9\",\"payload\":{\"action_id\":\"move\",\"params\":{\"x\":1}}}"},
        {"start_game", "{}", "\"payload\":{\"action_id\":\"start_game\",\"params\":{}}}"},
        {"set_ready", "{}", "\"payload\":{\"action_id\":\"ready\",\"params\":{\"ready\":true}}}"},
        {"set_ready", "{\"ready\":false}", "\"params\":{\"ready\":false}}}"},
        {"kick", "{\"peer_id\":\"p2\"}", "\"payload\":{\"action_id\":\"kick\",\"params\":{\"peer_id\":\"p2\"}}}"},
        {"send_chat", "{\"message\":\"" + [] { std::string t; for (int i = 0; i < 300; ++i) t += "\xc3\xbc"; return t; }() + "\"}",
         "\"layer\":\"chat\",\"op\":\"chat_lobby\",\"lobby\":\"L9\",\"payload\":{\"message\":\"" + [] { std::string t; for (int i = 0; i < 256; ++i) t += "\xc3\xbc"; return t; }() + "\",\"meta\":{}}}"},
        {"get_lobby_data", "{}", "\"op\":\"get_data\",\"lobby\":\"L9\",\"payload\":{\"scope\":\"lobby\",\"lobby_id\":\"L9\",\"keys\":[\"public_data\",\"tags\"]}}"}};
    int id = 3;
    for (const auto& test : cases) {
        const blazium::Result out = game.lobby(test.name, test.args);
        expect(out.data_json == "{\"request_id\":\"" + std::to_string(id++) + "\",\"lobby\":\"L9\"}", std::string(test.name) + " gives the number of the request");
        expect(has(game.pipe.sent.back(), test.sent), std::string(test.name) + " sends " + test.sent);
    }
    game.lobby("list_lobbies");
    expect(game.asked.size() == 2 && has(game.pipe.sent.back(), "\"op\":\"list_lobbies\""), "a list needs no new connection");
    game.server("{\"id\":\"10\",\"ok\":true,\"payload\":{\"lobbies\":[]}}");
    expect(has(game.result(2).data_json, "\"lobbies\":[]"), "the list");

    game.heard.clear();
    for (const char* text : {"not json", "[1]", "{\"op\":\"x\"", ""}) {
        game.server(text);
    }
    expect(game.heard.empty(), "broken messages do not reach the game");
    const int closed = game.pipe.closed;
    expect(game.lobby("leave_lobby").ok && has(game.pipe.sent.back(), "\"op\":\"leave_lobby\"") && game.pipe.closed == closed + 1, "leave");
    expect(game.lobby("is_open").data_json == "{\"open\":false}" && game.lobby("current_lobby_id").data_json == "{\"lobby_id\":\"\"}", "nothing is left");
    game.client.update(game.now);
    expect(game.heard.empty(), "the game knows that it left");

    // The token is still good, and a join names its lobby.
    game.lobby("join_lobby", "{\"lobby_id\":\"L5\"}");
    expect(game.asked.size() == 3 && game.asked[2].url == kService + "lobbies/" + kGame + "/join" && game.asked[2].body == "{\"game_uid\":\"" + kGame + "\",\"lobby_id\":\"L5\"}", "join");
    game.admit();
    game.event(blazium::SocketEvent::Opened);
    game.server("{\"op\":\"authorized\",\"payload\":{\"user_id\":\"peer-1\"}}");
    game.server("{\"id\":\"2\",\"ok\":true,\"payload\":{}}");
    expect(has(game.result(3).data_json, "\"lobby\":\"L5\""), "joined");
}

void what_goes_wrong() {
    {
        Game guest("");
        guest.call("games", "configure_analytics", "{\"app_id\":\"" + kGame + "\"}");
        expect(guest.lobby("list_lobbies").code == "AUTH_REQUIRED" && guest.asked.empty(), "a guest");
    }
    {
        Game game;
        game.lobby("list_lobbies");
        game.token();
        expect(game.asked[1].body == "{\"game_uid\":\"" + kGame + "\"}", "a list names no lobby");
        game.service(403, "{\"error\":{\"key\":\"banned\",\"message\":\"no\"}}");
        const blazium::Result out = game.result();
        expect(out.code == "AUTH_REQUIRED" && out.message == "no" && out.status == 403, "not admitted");
        game.lobby("list_lobbies");
        game.service(0, "");
        expect(game.result(2).code == "NETWORK", "no network");
        game.lobby("list_lobbies");
        game.service(200, "{\"data\":{}}");
        expect(game.result(3).code == "SERVER_ERROR" && game.pipe.urls.empty(), "no ticket");
        game.pipe.works = false;
        game.lobby("list_lobbies");
        game.admit();
        expect(game.result(4).code == "NETWORK", "no connection");
    }
    {
        Game game;
        game.lobby("list_lobbies");
        game.token();
        game.service(401, "{}");
        expect(game.asked.size() == 3 && has(game.asked[2].url, "/tokens"), "a new token after a 401");
        game.token();
        game.service(401, "{}");
        expect(game.asked.size() == 4 && game.result().code == "AUTH_REQUIRED", "but only once");
    }
    {
        Game game;
        game.lobby("join_lobby", "{\"lobby_id\":\"L5\",\"password\":\"x\"}");
        game.enter();
        game.server("{\"id\":\"2\",\"ok\":false,\"err\":{\"code\":\"wrong_password\",\"msg\":\"wrong password\"}}");
        const blazium::Result out = game.result();
        expect(out.code == "wrong_password" && out.message == "wrong password" && game.lobby("is_open").data_json == "{\"open\":false}", "refused");
    }
    {
        Game game;
        game.lobby("create_lobby", "{\"lobby_type\":\"relay\"}");
        game.token();
        game.admit();
        game.event(blazium::SocketEvent::Opened);
        game.server("{\"id\":\"1\",\"ok\":false,\"err\":{\"code\":\"bad_ticket\"}}");
        expect(game.result().code == "bad_ticket" && !game.pipe.up, "a refused ticket");
    }
    {
        Game game;
        game.create();
        game.lobby("list_lobbies");
        game.event(blazium::SocketEvent::Closed);
        expect(game.heard.size() == 1 && game.heard[0] == "lobby.closed {\"reason\":\"connection_lost\",\"lobby\":\"L1\"}", "the game hears that the connection is gone");
        expect(game.result(2).code == "NETWORK" && game.lobby("send_chat", "{\"message\":\"a\"}").code == "NO_LOBBY", "and calls say so");
    }
    {
        Game game;
        game.create();
        game.lobby("list_lobbies");
        game.now += 19999;
        game.client.update(game.now);
        expect(has(game.result(2).data_json, "\"pending\":true"), "patience");
        game.now += 1;
        game.client.update(game.now);
        expect(game.result(2).code == "NETWORK" && game.lobby("is_open").data_json == "{\"open\":true}", "a list without an answer ends, the lobby stays");
        game.lobby("join_lobby", "{\"lobby_id\":\"L2\"}");
        expect(!game.pipe.up, "another lobby needs a new connection");
        game.now -= 3600 * 1000; // the clock is set back
        game.client.update(game.now);
        game.now += 20000;
        game.client.update(game.now);
        expect(game.result(3).code == "NETWORK", "the way in ends too");
        const size_t asked = game.asked.size();
        game.admit();
        expect(game.pipe.urls.size() == 1 && game.asked.size() == asked, "a late ticket opens nothing");
    }
    {
        // {"user_uid":"player-one"} twice, then {"uid":"player-two"}
        Game game("a.eyJ1c2VyX3VpZCI6InBsYXllci1vbmUifQ.1");
        game.create();
        expect(has(game.pipe.sent[0], "\"user_id\":\"player-one\""), "the ticket names the player");
        const auto restore = [&](const std::string& login) { game.call("games", "restore_session", "{\"token\":\"" + login + "\",\"game_uid\":\"" + kGame + "\"}"); };
        restore("a.eyJ1c2VyX3VpZCI6InBsYXllci1vbmUifQ.2");
        game.client.update(game.now);
        expect(game.lobby("is_open").data_json == "{\"open\":true}", "a fresh session of the same player stays in the lobby");
        const size_t sent = game.pipe.sent.size();
        restore("a.eyJ1aWQiOiJwbGF5ZXItdHdvIn0.3");
        expect(game.lobby("send_action", "{\"action_id\":\"move\"}").code == "NO_LOBBY" && game.pipe.sent.size() == sent && !game.pipe.up, "another player never acts in this lobby");
        game.client.update(game.now);
        expect(game.heard.size() == 1 && has(game.heard[0], "account_changed"), "and the game hears why");
    }
    {
        Game game;
        game.create();
        for (int i = 0; i < 300; ++i) {
            blazium::SocketEvent event;
            event.kind = blazium::SocketEvent::Text;
            event.text = "{\"op\":\"tick\",\"n\":" + std::to_string(i) + "}";
            game.pipe.events.push_back(event);
        }
        game.client.update(game.now);
        expect(game.heard.size() == 256, "a flood is spread over frames");
        game.client.update(game.now);
        expect(game.heard.size() == 300 && has(game.heard[299], "299"), "in order and complete");
        // A listener that leaves in the middle.
        int calls = 0;
        game.client.set_listener([&](const std::string&, const std::string&) {
            ++calls;
            game.lobby("leave_lobby");
        });
        game.server("{\"op\":\"over\"}");
        expect(calls == 1 && !game.pipe.up, "a listener may leave");
    }
    {
        Game game;
        game.create();
        game.client.close(game.now);
        expect(!game.pipe.up, "the end of the game closes the connection");
    }
    {
        Game game;
        game.client.set_lobby_socket(nullptr);
        expect(game.lobby("send_action", "{}").code == "not_supported", "without a connection nothing changes");
    }
}

// On macOS and iOS nobody checks who the server is. The login and the tokens stay on the device.
void server_not_checked() {
    Game game;
    game.client.set_login_allowed(false);
    for (const char* name : {"create_lobby", "join_lobby", "list_lobbies", "subscribe_lobbies", "send_action", "send_chat"}) {
        expect(game.lobby(name, "{\"lobby_type\":\"relay\",\"lobby_id\":\"L1\"}").code == "SERVER_NOT_CHECKED", std::string(name) + " sends nothing");
    }
    expect(game.asked.empty() && game.pipe.urls.empty(), "no request and no connection");
    expect(game.lobby("is_open").ok && game.lobby("leave_lobby").ok, "what sends nothing still answers");
    game.client.set_login_allowed(true);
    game.create();
    expect(game.pipe.up, "the developer turned it on");
}

} // namespace

int main() {
    frames();
    chat_refusal();
    into_a_lobby();
    what_goes_wrong();
    server_not_checked();
    if (g_failures != 0) {
        std::cerr << g_failures << " failure(s)\n";
        return EXIT_FAILURE;
    }
    std::cout << "blazium lobby tests passed\n";
    return EXIT_SUCCESS;
}

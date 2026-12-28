// Copyright 2020-2026 The Defold Foundation
// Copyright 2014-2020 King
// Copyright 2009-2014 Ragnar Svensson, Christian Murray
// Licensed under the Defold License version 1.0 (the "License"); you may not use
// this file except in compliance with the License.
//
// You may obtain a copy of the License, together with FAQs at
// https://www.defold.com/license

#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <string>

namespace blazium {

struct SocketEvent {
    enum Kind { Opened, Text, Closed };
    Kind kind = Closed;
    std::string text; // the message, or why the connection ended
};

std::string ws_accept(const std::string& key);

// The client side of one WebSocket (RFC 6455) for text messages. It only turns bytes into messages and back:
// the owner moves the bytes. Not safe for use from two threads at once.
class WebSocket {
public:
    // key is 16 random bytes in base64. Empty makes a new one.
    WebSocket(const std::string& host, const std::string& path, const std::string& key = "");

    // Bytes that must go to the server now.
    std::string take_output();
    // Bytes that came from the server.
    void feed(const char* data, size_t size);
    // The connection below ended.
    void lost();
    bool send(const std::string& text);
    // Asks whether the server is still there. Any answer of it counts.
    void ping();
    // Says goodbye. The owner sends the output and then closes the connection.
    void close(int code = 1000);
    bool next(SocketEvent& out);
    bool open() const { return state_ == State::Open; }
    bool finished() const { return state_ == State::Closed; }

private:
    enum class State { Handshake, Open, Closed };
    void frame(int opcode, const std::string& data);
    void end(const std::string& reason);
    void refuse(int code, const std::string& reason);
    bool read_handshake();
    bool read_frame();

    State state_ = State::Handshake;
    std::string key_;
    std::string in_;
    std::string out_;
    std::string message_;
    bool in_message_ = false;
    std::deque<SocketEvent> events_;
};

} // namespace blazium

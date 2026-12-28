// Copyright 2020-2026 The Defold Foundation
// Copyright 2014-2020 King
// Copyright 2009-2014 Ragnar Svensson, Christian Murray
// Licensed under the Defold License version 1.0 (the "License"); you may not use
// this file except in compliance with the License.
//
// You may obtain a copy of the License, together with FAQs at
// https://www.defold.com/license

#include "blazium_ws.hpp"

#include "blazium_api.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>

namespace blazium {
namespace {

constexpr size_t kMaxHeader = 16 * 1024;
constexpr size_t kMaxMessage = 1024 * 1024;

std::string random16() {
    const std::string hex = new_random_hex32();
    std::string out;
    for (size_t i = 0; i + 1 < hex.size(); i += 2) {
        out += static_cast<char>(std::strtoul(hex.substr(i, 2).c_str(), nullptr, 16));
    }
    return out;
}

// FIPS 180-4. The handshake asks for it, it protects nothing here.
std::string sha1(std::string text) {
    uint32_t h[5] = {0x67452301u, 0xefcdab89u, 0x98badcfeu, 0x10325476u, 0xc3d2e1f0u};
    const uint64_t bits = static_cast<uint64_t>(text.size()) * 8;
    text += static_cast<char>(0x80);
    while (text.size() % 64 != 56) {
        text += '\0';
    }
    for (int i = 56; i >= 0; i -= 8) {
        text += static_cast<char>(bits >> i & 0xff);
    }
    const auto turn = [](uint32_t v, int n) { return v << n | v >> (32 - n); };
    for (size_t at = 0; at < text.size(); at += 64) {
        uint32_t w[80];
        for (size_t i = 0; i < 16; ++i) {
            w[i] = 0;
            for (size_t b = 0; b < 4; ++b) {
                w[i] = w[i] << 8 | static_cast<unsigned char>(text[at + i * 4 + b]);
            }
        }
        for (int i = 16; i < 80; ++i) {
            w[i] = turn(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        }
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
        for (int i = 0; i < 80; ++i) {
            const uint32_t f = i < 20 ? (b & c) | (~b & d) : i < 40 ? b ^ c ^ d : i < 60 ? (b & c) | (b & d) | (c & d) : b ^ c ^ d;
            const uint32_t k = i < 20 ? 0x5a827999u : i < 40 ? 0x6ed9eba1u : i < 60 ? 0x8f1bbcdcu : 0xca62c1d6u;
            const uint32_t next = turn(a, 5) + f + e + k + w[i];
            e = d;
            d = c;
            c = turn(b, 30);
            b = a;
            a = next;
        }
        h[0] += a;
        h[1] += b;
        h[2] += c;
        h[3] += d;
        h[4] += e;
    }
    std::string out;
    for (uint32_t word : h) {
        for (int i = 24; i >= 0; i -= 8) {
            out += static_cast<char>(word >> i & 0xff);
        }
    }
    return out;
}

std::string lower(std::string text) {
    for (char& c : text) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return text;
}

std::string trimmed(const std::string& text) {
    const size_t first = text.find_first_not_of(" \t");
    return first == std::string::npos ? "" : text.substr(first, text.find_last_not_of(" \t") - first + 1);
}

// Whether a list like "keep-alive, Upgrade" has the word.
bool lists(const std::string& value, const std::string& word) {
    size_t from = 0;
    while (from <= value.size()) {
        const size_t to = std::min(value.find(',', from), value.size());
        if (lower(trimmed(value.substr(from, to - from))) == word) {
            return true;
        }
        from = to + 1;
    }
    return false;
}

bool is_utf8(const std::string& text) {
    size_t i = 0;
    while (i < text.size()) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        const size_t more = c < 0x80 ? 0 : c >= 0xc2 && c <= 0xdf ? 1 : c >= 0xe0 && c <= 0xef ? 2 : c >= 0xf0 && c <= 0xf4 ? 3 : 4;
        if (more == 4 || i + more >= text.size()) {
            return false;
        }
        for (size_t k = 1; k <= more; ++k) {
            const unsigned char n = static_cast<unsigned char>(text[i + k]);
            const unsigned char low = k > 1 ? 0x80 : c == 0xe0 ? 0xa0 : c == 0xf0 ? 0x90 : 0x80;
            const unsigned char high = k > 1 ? 0xbf : c == 0xed ? 0x9f : c == 0xf4 ? 0x8f : 0xbf;
            if (n < low || n > high) {
                return false;
            }
        }
        i += more + 1;
    }
    return true;
}

} // namespace

std::string ws_accept(const std::string& key) {
    return base64(sha1(key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"));
}

WebSocket::WebSocket(const std::string& host, const std::string& path, const std::string& key)
    : key_(key.empty() ? base64(random16()) : key) {
    out_ = "GET " + path + " HTTP/1.1\r\nHost: " + host + "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: " + key_ +
           "\r\nSec-WebSocket-Version: 13\r\n\r\n";
}

std::string WebSocket::take_output() {
    std::string out;
    out.swap(out_);
    return out;
}

bool WebSocket::next(SocketEvent& out) {
    if (events_.empty()) {
        return false;
    }
    out = std::move(events_.front());
    events_.pop_front();
    return true;
}

void WebSocket::end(const std::string& reason) {
    if (state_ == State::Closed) {
        return;
    }
    state_ = State::Closed;
    in_.clear();
    message_.clear();
    SocketEvent event;
    event.text = reason;
    events_.push_back(event);
}

void WebSocket::lost() { end("connection lost"); }

// A client masks every frame with new random bytes.
void WebSocket::frame(int opcode, const std::string& data) {
    out_ += static_cast<char>(0x80 | opcode);
    if (data.size() < 126) {
        out_ += static_cast<char>(0x80 | data.size());
    } else {
        const bool big = data.size() > 0xffff;
        out_ += static_cast<char>(0x80 | (big ? 127 : 126));
        for (int i = big ? 56 : 8; i >= 0; i -= 8) {
            out_ += static_cast<char>(static_cast<uint64_t>(data.size()) >> i & 0xff);
        }
    }
    const std::string mask = random16().substr(0, 4);
    out_ += mask;
    for (size_t i = 0; i < data.size(); ++i) {
        out_ += static_cast<char>(data[i] ^ mask[i % 4]);
    }
}

bool WebSocket::send(const std::string& text) {
    if (state_ != State::Open || text.size() > kMaxMessage || !is_utf8(text)) {
        return false;
    }
    frame(1, text);
    return true;
}

void WebSocket::ping() {
    if (state_ == State::Open) {
        frame(9, "");
    }
}

void WebSocket::close(int code) {
    if (state_ == State::Open) {
        frame(8, {static_cast<char>(code >> 8 & 0xff), static_cast<char>(code & 0xff)});
    }
    end("closed");
}

void WebSocket::refuse(int code, const std::string& reason) {
    if (state_ == State::Open) {
        frame(8, {static_cast<char>(code >> 8 & 0xff), static_cast<char>(code & 0xff)});
    }
    end(reason);
}

void WebSocket::feed(const char* data, size_t size) {
    if (state_ == State::Closed) {
        return;
    }
    in_.append(data, size);
    while (state_ != State::Closed && (state_ == State::Handshake ? read_handshake() : read_frame())) {
    }
}

// True when something was read and there may be more.
bool WebSocket::read_handshake() {
    const size_t stop = in_.find("\r\n\r\n");
    if (stop == std::string::npos || stop > kMaxHeader) {
        if (in_.size() > kMaxHeader) {
            end("the answer to the handshake is too long");
        }
        return false;
    }
    const std::string head = in_.substr(0, stop + 2);
    in_.erase(0, stop + 4);
    const size_t first = head.find("\r\n");
    const std::string status = head.substr(0, first);
    if (status.compare(0, 12, "HTTP/1.1 101") != 0 || (status.size() > 12 && status[12] != ' ')) {
        end("the server refused the connection: " + status.substr(0, 64));
        return false;
    }
    bool upgrade = false, connection = false, accept = false, extra = false;
    for (size_t at = first + 2; at < head.size();) {
        const size_t to = head.find("\r\n", at);
        const std::string line = head.substr(at, to - at);
        at = to + 2;
        const size_t colon = line.find(':');
        if (colon == std::string::npos) {
            continue;
        }
        const std::string name = lower(line.substr(0, colon));
        const std::string value = trimmed(line.substr(colon + 1));
        upgrade = upgrade || (name == "upgrade" && lower(value) == "websocket");
        connection = connection || (name == "connection" && lists(value, "upgrade"));
        accept = accept || (name == "sec-websocket-accept" && value == ws_accept(key_));
        // We asked for no extension and no protocol, so the server must not choose one.
        extra = extra || name == "sec-websocket-extensions" || name == "sec-websocket-protocol";
    }
    if (!upgrade || !connection || !accept || extra) {
        end("this is not a WebSocket answer");
        return false;
    }
    state_ = State::Open;
    SocketEvent event;
    event.kind = SocketEvent::Opened;
    events_.push_back(event);
    return true;
}

bool WebSocket::read_frame() {
    if (in_.size() < 2) {
        return false;
    }
    const auto byte = [this](size_t i) { return static_cast<unsigned char>(in_[i]); };
    const bool last = (byte(0) & 0x80) != 0;
    const int opcode = byte(0) & 0x0f;
    const bool control = opcode >= 8;
    uint64_t size = byte(1) & 0x7f;
    if ((byte(0) & 0x70) != 0 || (byte(1) & 0x80) != 0 || (control && (!last || size > 125)) || (opcode > 2 && opcode < 8) || opcode > 10) {
        refuse(1002, "the server broke the protocol");
        return false;
    }
    size_t head = 2;
    if (size >= 126) {
        const size_t more = size == 126 ? 2 : 8;
        if (in_.size() < 2 + more) {
            return false;
        }
        size = 0;
        for (size_t i = 0; i < more; ++i) {
            size = size << 8 | byte(2 + i);
        }
        head += more;
    }
    if (size > kMaxMessage || (!control && message_.size() + size > kMaxMessage)) {
        refuse(1009, "a message is larger than 1 MiB");
        return false;
    }
    if (in_.size() < head + size) {
        return false;
    }
    const std::string data = in_.substr(head, static_cast<size_t>(size));
    in_.erase(0, head + static_cast<size_t>(size));
    if (opcode == 9) {
        frame(10, data);
    } else if (opcode == 8) {
        if (data.size() == 1) {
            refuse(1002, "the server broke the protocol");
        } else {
            frame(8, data.substr(0, 2)); // the answer has the same number
            end("the server closed the connection");
        }
    } else if (opcode == 2) {
        refuse(1003, "the server sent something else than text");
    } else if (opcode != 10) {
        if ((opcode == 0) != in_message_) {
            refuse(1002, "the server broke the protocol");
            return false;
        }
        message_ += data;
        in_message_ = !last;
        if (last) {
            SocketEvent event;
            event.kind = SocketEvent::Text;
            event.text.swap(message_);
            if (!is_utf8(event.text)) {
                refuse(1007, "the server sent broken text");
                return false;
            }
            events_.push_back(std::move(event));
        }
    }
    return state_ == State::Open;
}

} // namespace blazium

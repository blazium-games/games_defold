// Copyright 2020-2026 The Defold Foundation
// Copyright 2014-2020 King
// Copyright 2009-2014 Ragnar Svensson, Christian Murray
// Licensed under the Defold License version 1.0 (the "License"); you may not use
// this file except in compliance with the License.
//
// You may obtain a copy of the License, together with FAQs at
// https://www.defold.com/license

#if !defined(__EMSCRIPTEN__)

#include "blazium_socket.h"

#include <dmsdk/dlib/socket.h>
#include <dmsdk/dlib/sslsocket.h>
#include <dmsdk/dlib/thread.h>

#include <atomic>
#include <chrono>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace {

using Clock = std::chrono::steady_clock;

const int64_t kDialMicroseconds = 10 * 1000 * 1000; // for a slow phone network. The end of the game cuts it short
const int kReadMicroseconds = 10 * 1000; // a message of the game waits for this at most
// Messages that the game did not take yet. With more, the thread stops reading.
const size_t kMaxWaiting = 1024;
const size_t kMaxWaitingBytes = 4 * 1024 * 1024;

// One connection. The thread and the game share it, and the last of them frees it.
struct Connection {
    std::string host;
    std::string path;
    std::mutex lock; // for the two queues
    std::deque<std::string> outgoing;
    std::deque<blazium::SocketEvent> incoming;
    size_t incoming_bytes = 0;
    std::atomic<bool> open{false};
    std::atomic<bool> stop{false};
    std::atomic<bool> done{false};
    int cancel = 0; // read by Defold while it looks up the address
    std::mutex wire_lock; // for the next two
    dmSocket::Socket wire = dmSocket::INVALID_SOCKET_HANDLE; // while the thread may wait in it
    bool talking = false; // after the handshake
    dmThread::Thread thread = 0;
};

// Ends a wait of the thread in its socket. Defold has no call to cancel a handshake. Only for the end of the game:
// after the close on Windows, a new connection could get the number that the thread still uses.
void Interrupt(Connection& connection, bool also_talking) {
    std::lock_guard<std::mutex> hold(connection.wire_lock);
    if (connection.wire == dmSocket::INVALID_SOCKET_HANDLE || (connection.talking && !also_talking)) {
        return;
    }
#if defined(_WIN32)
    // On Windows a shutdown does not wake the thread, only a close does. On the others it is the other way round.
    dmSocket::Delete(connection.wire);
    connection.wire = dmSocket::INVALID_SOCKET_HANDLE;
#else
    dmSocket::Shutdown(connection.wire, dmSocket::SHUTDOWNTYPE_READWRITE);
#endif
}

void CloseWire(Connection& connection) {
    std::lock_guard<std::mutex> hold(connection.wire_lock);
    if (connection.wire != dmSocket::INVALID_SOCKET_HANDLE) {
        dmSocket::Shutdown(connection.wire, dmSocket::SHUTDOWNTYPE_READWRITE); // the goodbye still goes out
        dmSocket::Delete(connection.wire);
        connection.wire = dmSocket::INVALID_SOCKET_HANDLE;
    }
    connection.talking = false;
}

// Connects without a wait that nobody can end: Defold's own Dial has one.
// connect_end: until then a server must take the connection. reached: one did, so another address does not help.
dmSSLSocket::Socket Dial(Connection& connection, bool ipv4, Clock::time_point connect_end, Clock::time_point end, bool& reached) {
    const auto left = [](Clock::time_point until) {
        return std::chrono::duration_cast<std::chrono::microseconds>(until - Clock::now()).count();
    };
    dmSocket::Address address;
    const int64_t look_up = left(connect_end);
    if (connection.stop || look_up <= 0 ||
        dmSocket::GetHostByNameT(connection.host.c_str(), &address, static_cast<uint64_t>(look_up), &connection.cancel, ipv4, !ipv4) != dmSocket::RESULT_OK) {
        return dmSSLSocket::INVALID_SOCKET_HANDLE;
    }
    dmSocket::Socket wire = dmSocket::INVALID_SOCKET_HANDLE;
    if (dmSocket::New(address.m_family, dmSocket::TYPE_STREAM, dmSocket::PROTOCOL_TCP, &wire) != dmSocket::RESULT_OK) {
        return dmSSLSocket::INVALID_SOCKET_HANDLE;
    }
    bool connected = false;
    if (dmSocket::SetBlocking(wire, false) == dmSocket::RESULT_OK && dmSocket::Connect(wire, address, 443) == dmSocket::RESULT_OK) {
        while (!connected && !connection.stop && left(connect_end) > 0) {
            dmSocket::Selector selector;
            dmSocket::SelectorSet(&selector, dmSocket::SELECTOR_KIND_WRITE, wire);
            const dmSocket::Result result = dmSocket::Select(&selector, 20 * 1000);
            if (result != dmSocket::RESULT_OK && result != dmSocket::RESULT_WOULDBLOCK && result != dmSocket::RESULT_INTR) {
                break;
            }
            if (result == dmSocket::RESULT_OK && dmSocket::SelectorIsSet(&selector, dmSocket::SELECTOR_KIND_EXCEPT, wire)) {
                break; // refused
            }
            connected = result == dmSocket::RESULT_OK;
        }
    }
    connected = connected && dmSocket::SetBlocking(wire, true) == dmSocket::RESULT_OK;
    const int64_t rest = left(end);
    {
        std::lock_guard<std::mutex> hold(connection.wire_lock);
        if (!connected || connection.stop || rest <= 0) { // stop is set before Interrupt looks here
            dmSocket::Delete(wire);
            return dmSSLSocket::INVALID_SOCKET_HANDLE;
        }
        connection.wire = wire;
    }
    reached = true;
    dmSSLSocket::Socket socket = dmSSLSocket::INVALID_SOCKET_HANDLE;
    const bool ready = dmSSLSocket::New(wire, connection.host.c_str(), static_cast<uint64_t>(rest), &socket) == dmSSLSocket::RESULT_OK;
    {
        std::lock_guard<std::mutex> hold(connection.wire_lock);
        if (ready && !connection.stop && connection.wire != dmSocket::INVALID_SOCKET_HANDLE) {
            connection.talking = true;
            return socket;
        }
    }
    if (ready) {
        dmSSLSocket::Delete(socket);
    }
    CloseWire(connection);
    return dmSSLSocket::INVALID_SOCKET_HANDLE;
}

bool SendAll(dmSSLSocket::Socket socket, const std::string& bytes, const Connection& connection) {
    const Clock::time_point end = Clock::now() + std::chrono::seconds(10);
    size_t at = 0;
    while (at < bytes.size()) {
        int sent = 0;
        const int size = static_cast<int>(bytes.size() - at < 16384 ? bytes.size() - at : 16384);
        const dmSocket::Result result = dmSSLSocket::Send(socket, bytes.data() + at, size, &sent);
        if (connection.stop && (result != dmSocket::RESULT_OK || sent != size)) {
            return false;
        }
        if (result == dmSocket::RESULT_OK && sent > 0) {
            at += static_cast<size_t>(sent);
        } else if ((result != dmSocket::RESULT_TRY_AGAIN && result != dmSocket::RESULT_WOULDBLOCK) || Clock::now() > end) {
            return false;
        } else {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
    return true;
}

// Moves the events to the game.
void GiveEvents(Connection& connection, blazium::WebSocket& web) {
    blazium::SocketEvent event;
    std::lock_guard<std::mutex> hold(connection.lock);
    while (web.next(event)) {
        connection.incoming_bytes += event.text.size();
        connection.incoming.push_back(std::move(event));
    }
}

void Talk(Connection& connection, dmSSLSocket::Socket socket, blazium::WebSocket& web) {
    std::vector<char> buffer(16 * 1024);
    Clock::time_point heard = Clock::now();
    Clock::time_point asked = heard;
    bool waiting_for_pong = false;
    while (!web.finished()) {
        std::deque<std::string> outgoing;
        bool full = false;
        const bool stop = connection.stop; // first this: what the game sent before it left still goes out
        {
            std::lock_guard<std::mutex> hold(connection.lock);
            outgoing.swap(connection.outgoing);
            full = connection.incoming.size() > kMaxWaiting || connection.incoming_bytes > kMaxWaitingBytes;
        }
        for (const std::string& text : outgoing) {
            web.send(text);
        }
        if (stop) {
            web.close();
        }
        const Clock::time_point now = Clock::now();
        if (web.open() && !waiting_for_pong && now - heard > std::chrono::seconds(30)) {
            web.ping();
            asked = now;
            waiting_for_pong = true;
        } else if (waiting_for_pong && now - asked > std::chrono::seconds(30)) {
            web.lost(); // a phone can lose its network without any sign
        }
        const std::string bytes = web.take_output();
        if (!bytes.empty() && !SendAll(socket, bytes, connection)) {
            web.lost();
        }
        if (web.finished()) {
            break;
        }
        if (full) {
            heard = now; // the server is not silent, nobody listens
            waiting_for_pong = false;
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            continue;
        }
        int size = 0;
        const dmSocket::Result result = dmSSLSocket::Receive(socket, buffer.data(), static_cast<int>(buffer.size()), &size);
        if (result == dmSocket::RESULT_OK && size > 0) {
            heard = Clock::now();
            waiting_for_pong = false;
            web.feed(buffer.data(), static_cast<size_t>(size));
            const std::string answer = web.take_output(); // a pong or a goodbye, also when this was the end
            if (!answer.empty() && !SendAll(socket, answer, connection)) {
                web.lost();
            }
        } else if (result == dmSocket::RESULT_WOULDBLOCK || result == dmSocket::RESULT_TRY_AGAIN) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10)); // on Apple systems Receive does not wait
        } else {
            web.lost();
        }
        GiveEvents(connection, web);
    }
}

void Work(void* context) {
    std::unique_ptr<std::shared_ptr<Connection>> mine(static_cast<std::shared_ptr<Connection>*>(context));
    Connection& connection = **mine;
    blazium::WebSocket web(connection.host, connection.path);
    const Clock::time_point end = Clock::now() + std::chrono::microseconds(kDialMicroseconds);
    bool reached = false;
    dmSSLSocket::Socket socket = Dial(connection, true, end - std::chrono::microseconds(kDialMicroseconds / 2), end, reached);
    if (!reached) {
        socket = Dial(connection, false, end, end, reached); // some phone networks have only IPv6
    }
    if (socket != dmSSLSocket::INVALID_SOCKET_HANDLE) {
        {
            std::lock_guard<std::mutex> hold(connection.wire_lock);
            if (connection.wire != dmSocket::INVALID_SOCKET_HANDLE) {
                dmSocket::SetNoDelay(connection.wire, true);
            }
        }
        dmSSLSocket::SetReceiveTimeout(socket, kReadMicroseconds);
        Talk(connection, socket, web);
        dmSSLSocket::Delete(socket);
        CloseWire(connection);
    }
    web.lost(); // nothing when it ended already
    connection.open = false;
    GiveEvents(connection, web);
    connection.done = true;
}

class Socket : public blazium::LobbySocket {
public:
    bool open(const std::string& url) override {
        close();
        clean(false);
        const std::string scheme = "wss://";
        const size_t slash = url.find('/', scheme.size());
        if (url.compare(0, scheme.size(), scheme) != 0 || slash == std::string::npos) {
            return false;
        }
        now_ = std::make_shared<Connection>();
        now_->host = url.substr(scheme.size(), slash - scheme.size());
        now_->path = url.substr(slash);
        now_->open = true;
        std::shared_ptr<Connection>* context = new std::shared_ptr<Connection>(now_);
        now_->thread = dmThread::New(Work, 0x80000, context, "blazium_lobby");
        if (now_->thread == 0) {
            delete context;
            now_.reset();
            return false;
        }
        return true;
    }

    bool send(const std::string& text) override {
        if (!now_ || !now_->open) {
            return false;
        }
        std::lock_guard<std::mutex> hold(now_->lock);
        now_->outgoing.push_back(text);
        return true;
    }

    bool next(blazium::SocketEvent& out) override {
        if (!now_) {
            return false;
        }
        std::lock_guard<std::mutex> hold(now_->lock);
        if (now_->incoming.empty()) {
            return false;
        }
        out = std::move(now_->incoming.front());
        now_->incoming.pop_front();
        now_->incoming_bytes -= out.text.size();
        return true;
    }

    // The thread says goodbye to the server. Nobody waits for it here.
    void close() override {
        if (now_) {
            now_->stop = true;
            now_->cancel = 1;
            old_.push_back(now_);
            now_.reset();
        }
    }

    // Ordinary closes stay asynchronous. At shutdown all workers must finish before Defold
    // tears down the network services that they use. They get a second to say goodbye.
    void clean(bool last) {
        const Clock::time_point end = Clock::now() + std::chrono::seconds(1);
        for (size_t i = 0; last && i < old_.size(); ++i) {
            Interrupt(*old_[i], false); // a handshake has nobody to say goodbye to
        }
        for (size_t i = 0; i < old_.size();) {
            if (!last && !old_[i]->done) {
                ++i;
                continue;
            }
            while (!old_[i]->done && Clock::now() < end) {
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
            if (!old_[i]->done) {
                Interrupt(*old_[i], true);
            }
            dmThread::Join(old_[i]->thread);
            old_.erase(old_.begin() + static_cast<std::ptrdiff_t>(i));
        }
    }

private:
    std::shared_ptr<Connection> now_;
    std::vector<std::shared_ptr<Connection>> old_;
};

Socket g_Socket;

} // namespace

blazium::LobbySocket* BlaziumGames_LobbySocket() { return &g_Socket; }

void BlaziumGames_StopLobbySocket() {
    g_Socket.close();
    g_Socket.clean(true);
}

#endif

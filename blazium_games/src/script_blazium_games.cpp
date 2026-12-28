// Copyright 2020-2026 The Defold Foundation
// Copyright 2014-2020 King
// Copyright 2009-2014 Ragnar Svensson, Christian Murray
// Licensed under the Defold License version 1.0 (the "License"); you may not use
// this file except in compliance with the License.
//
// You may obtain a copy of the License, together with FAQs at
// https://www.defold.com/license

#if !defined(__EMSCRIPTEN__)

#include "blazium_bind.h"
#include "blazium_picture.h"
#include "blazium_socket.h"

#include <dmsdk/dlib/http.h>
#include <dmsdk/extension/extension.hpp>
#include <dmsdk/dlib/log.h>

#include <functional>
#include <string>

static blazium::Client g_Client;

namespace {

// One request in flight. The callback runs on a network thread of the engine and frees it at the end.
struct Pending {
    blazium::HttpResponse m_Response;
    std::function<void(const blazium::HttpResponse&)> m_Done;
};

HttpCallbackResult OnHttp(HttpRequest*, void* user_data, const HttpResponseInfo* info) {
    Pending* pending = static_cast<Pending*>(user_data);
    const HttpResponseEvent event = HttpResponseGetEvent(info);
    if (event == HTTP_RESPONSE_EVENT_HEADER) {
        blazium::read_header(pending->m_Response, HttpResponseGetHeader(info), HttpResponseGetHeaderSize(info));
    } else if (event == HTTP_RESPONSE_EVENT_DATA) {
        // An answer is a few hundred bytes. Do not let a wrong server fill the memory.
        if (pending->m_Response.body.size() + HttpResponseGetDataSize(info) > 1024 * 1024) {
            pending->m_Response.too_large = true;
            return HTTP_CALLBACK_RESULT_CANCEL;
        }
        pending->m_Response.body.append(static_cast<const char*>(HttpResponseGetData(info)), HttpResponseGetDataSize(info));
    } else if (event == HTTP_RESPONSE_EVENT_COMPLETE) {
        const HttpResult result = HttpResponseGetResult(info);
        const bool answered = result == HTTP_RESULT_OK || result == HTTP_RESULT_NOT_200_OK;
        pending->m_Response.status = answered && !pending->m_Response.too_large ? HttpResponseGetStatusCode(info) : 0;
        pending->m_Done(pending->m_Response);
        delete pending;
    }
    return HTTP_CALLBACK_RESULT_CONTINUE;
}

bool StartHttp(HttpService* service, const blazium::HttpRequest& in, std::function<void(const blazium::HttpResponse&)> done) {
    HttpRequest* request = 0;
    if (HttpNewRequest(&request) != HTTP_RESULT_OK) {
        return false;
    }
    bool ok = HttpSetMethod(request, in.method.c_str()) == HTTP_RESULT_OK && HttpSetURL(request, in.url.c_str()) == HTTP_RESULT_OK &&
              (in.body.empty() || HttpSetRequestBody(request, in.body.data(), static_cast<uint32_t>(in.body.size())) == HTTP_RESULT_OK) &&
              HttpSetTimeout(request, static_cast<uint32_t>(in.timeout_seconds) * 1000 * 1000) == HTTP_RESULT_OK && HttpSetChunkedTransfer(request, 0) == HTTP_RESULT_OK &&
              HttpSetIgnoreCache(request, 1) == HTTP_RESULT_OK;
    for (const auto& header : in.headers) {
        ok = ok && HttpAddHeader(request, (header.first + ": " + header.second).c_str()) == HTTP_RESULT_OK;
    }
    if (!in.idempotency_key.empty()) {
        ok = ok && HttpAddHeader(request, ("Idempotency-Key: " + in.idempotency_key).c_str()) == HTTP_RESULT_OK;
    }
    if (!in.authorization.empty()) {
        ok = ok && HttpAddHeader(request, ("Authorization: " + in.authorization).c_str()) == HTTP_RESULT_OK;
    }
    Pending* pending = new Pending;
    pending->m_Done = std::move(done);
    HttpRequestHandle handle = HTTP_REQUEST_HANDLE_INVALID;
    ok = ok && HttpSetResponseCallback(request, OnHttp, pending) == HTTP_RESULT_OK && HttpPushRequest(service, request, &handle) == HTTP_RESULT_OK;
    if (!ok) {
        HttpDeleteRequest(request);
        delete pending;
    }
    return ok;
}

} // namespace

static dmExtension::Result Initialize(dmExtension::Params* params) {
    HttpService* service = static_cast<HttpService*>(ExtensionParamsGetContextByName(reinterpret_cast<ExtensionParams*>(params), HTTP_SERVICE_CONTEXT_NAME));
    if (service != 0) {
        g_Client.set_http([service](const blazium::HttpRequest& request, std::function<void(const blazium::HttpResponse&)> done) {
            return StartHttp(service, request, std::move(done));
        });
    }
    g_Client.set_lobby_socket(BlaziumGames_LobbySocket());
#ifdef __APPLE__
    // Defold checks no server there (its issue 14120), so the login of the player stays on the device unless the game wants otherwise.
    g_Client.set_login_allowed(dmConfigFile::GetInt(params->m_ConfigFile, "blazium_games.apple_unchecked_login", 0) == 1);
#endif
#ifdef DM_DEBUG
    g_Client.set_debug_engine(true);
    const char* certificates = dmConfigFile::GetString(params->m_ConfigFile, "network.ssl_certificates", "");
    const bool checked = certificates != 0 && certificates[0] != 0;
#ifdef __APPLE__
    if (checked) {
        dmLogWarning("blazium_games: leave network.ssl_certificates in game.project empty for macOS and iOS. "
                     "Up to Defold 1.14.2 every HTTPS request fails there when it is set (Defold issue 14120).");
    }
#else
    if (!checked) {
        dmLogWarning("blazium_games: set network.ssl_certificates in game.project to /builtins/ca-certificates/cacert.pem. "
                     "Without it, Defold does not check who the server is, and someone on the same network could read the player's login.");
    }
#endif
#else
    g_Client.set_debug_engine(false);
#endif
    g_Client.set_log([](bool warning, const std::string& line) {
        if (warning) {
            dmLogWarning("%s", line.c_str());
        } else {
            dmLogInfo("%s", line.c_str());
        }
    });
    BlaziumGames_SetRuntime(&g_Client, 0, false);
    BlaziumGames_WatchPicture(&g_Client);
    BlaziumGames_Register(params->m_L);
    dmLogInfo("blazium_games: registered");
    return dmExtension::RESULT_OK;
}

static dmExtension::Result Update(dmExtension::Params*) {
    g_Client.update();
    return dmExtension::RESULT_OK;
}

static dmExtension::Result Finalize(dmExtension::Params*) {
    g_Client.set_http(blazium::HttpStart());
    g_Client.close();
    g_Client.set_lobby_socket(0);
    BlaziumGames_StopLobbySocket();
    BlaziumGames_WatchPicture(0);
    BlaziumGames_SetRuntime(0, 0, false);
    return dmExtension::RESULT_OK;
}

static dmExtension::Result RegisterExtension(dmExtension::HExtension extension) {
    dmExtension::SetInitializeFn(extension, Initialize);
    BlaziumGames_RegisterPicture(extension);
    dmExtension::SetUpdateFn(extension, Update);
    dmExtension::SetFinalizeFn(extension, Finalize);
    return dmExtension::RESULT_OK;
}

DM_DECLARE_EXTENSION(BlaziumGamesExt, RegisterExtension, 0)

#endif

// Copyright 2020-2026 The Defold Foundation
// Copyright 2014-2020 King
// Copyright 2009-2014 Ragnar Svensson, Christian Murray
// Licensed under the Defold License version 1.0 (the "License"); you may not use
// this file except in compliance with the License.
//
// You may obtain a copy of the License, together with FAQs at
// https://www.defold.com/license

#include "blazium_bind.h"

#include <dmsdk/sdk.h>

#include <cstdlib>
#include <cstring>

extern "C" {
int BlaziumGames_HasHost();
char* BlaziumGames_Call(const char* method, const char* params);
char* BlaziumGames_Token(const char* url, const char* audience);
void BlaziumGames_Listen(void (*callback)(const char* name, const char* json));
}

namespace {

blazium::Client g_Client;

void OnEvent(const char* name, const char* json) {
    g_Client.emit(name ? name : "", json ? json : "{}");
}

class PageHost : public blazium::Host {
public:
    bool has_blazium() const override { return BlaziumGames_HasHost() != 0; }
    blazium::Result godot_call(const std::string& method, const std::string& params_json) override {
        return Parse(BlaziumGames_Call(method.c_str(), params_json.c_str()));
    }
    blazium::Result post_token(const std::string& url, const std::string& audience) override {
        return Parse(BlaziumGames_Token(url.c_str(), audience.c_str()));
    }

private:
    static blazium::Result Parse(char* text) {
        blazium::Result result;
        const std::string body = text ? text : "";
        if (text != 0) {
            std::free(text);
        }
        result.ok = body.find("\"ok\":true") != std::string::npos || body.find("\"ok\": true") != std::string::npos;
        if (result.ok) {
            result.data_json = body;
        } else {
            result.code = "NO_HOST";
            result.message = body.empty() ? "window.Blazium is not available" : body;
        }
        return result;
    }
};

PageHost g_Host;

} // namespace

static dmExtension::Result Initialize(dmExtension::Params* params) {
    BlaziumGames_Listen(OnEvent);
    BlaziumGames_SetRuntime(&g_Client, &g_Host, true);
    BlaziumGames_Register(params->m_L);
    dmLogInfo("blazium_games: web bridge registered");
    return dmExtension::RESULT_OK;
}

static dmExtension::Result Finalize(dmExtension::Params*) {
    BlaziumGames_SetRuntime(0, 0, false);
    return dmExtension::RESULT_OK;
}

static dmExtension::Result RegisterExtension(dmExtension::HExtension extension) {
    dmExtension::SetInitializeFn(extension, Initialize);
    dmExtension::SetFinalizeFn(extension, Finalize);
    return dmExtension::RESULT_OK;
}

DM_DECLARE_EXTENSION(BlaziumGamesExt, RegisterExtension, 0)

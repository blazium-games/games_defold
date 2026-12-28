// Copyright 2020-2026 The Defold Foundation
// Copyright 2014-2020 King
// Copyright 2009-2014 Ragnar Svensson, Christian Murray
// Licensed under the Defold License version 1.0 (the "License"); you may not use
// this file except in compliance with the License.
//
// You may obtain a copy of the License, together with FAQs at
// https://www.defold.com/license

#if defined(__EMSCRIPTEN__)

#include "blazium_bind.h"
#include "blazium_picture.h"

#include <dmsdk/extension/extension.hpp>
#include <dmsdk/dlib/log.h>

#include <cstdlib>
#include <cstring>

extern "C" {
void BlaziumGames_PageOrigin(char* buffer, int capacity);
int BlaziumGames_HasHost();
char* BlaziumGames_Call(const char* method, const char* params);
int BlaziumGames_Start(const char* method, const char* params);
int BlaziumGames_StartReport(const char* params);
char* BlaziumGames_Result(int id);
void BlaziumGames_Drop(int id);
char* BlaziumGames_Token(const char* url, const char* audience);
void BlaziumGames_Listen(void (*callback)(const char* name, const char* json));
}

namespace {

blazium::Client g_Client;

void OnEvent(const char* name, const char* json) {
    // Not at once: the page may send this while a script of the game runs.
    g_Client.emit_later(name ? name : "", json ? json : "{}");
}

class PageHost : public blazium::Host {
public:
    bool has_blazium() const override { return BlaziumGames_HasHost() != 0; }
    blazium::Result godot_call(const std::string& method, const std::string& params_json) override {
        return Parse(BlaziumGames_Call(method.c_str(), params_json.c_str()));
    }
    int godot_start(const std::string& method, const std::string& params_json) override {
        return BlaziumGames_Start(method.c_str(), params_json.c_str());
    }
    int start_bug_report(const std::string& params_json) override {
        return BlaziumGames_StartReport(params_json.c_str());
    }
    bool godot_result(int id, blazium::Result& out) override {
        char* text = BlaziumGames_Result(id);
        if (text == 0) {
            return false;
        }
        out = Parse(text);
        return true;
    }
    void godot_drop(int id) override { BlaziumGames_Drop(id); }
    blazium::Result post_token(const std::string& url, const std::string& audience) override {
        return Parse(BlaziumGames_Token(url.c_str(), audience.c_str()));
    }

private:
    static blazium::Result Parse(char* text) {
        const std::string body = text ? text : "";
        if (text != 0) {
            std::free(text);
        }
        return blazium::page_answer(body);
    }
};

PageHost g_Host;

} // namespace

static dmExtension::Result Initialize(dmExtension::Params* params) {
    BlaziumGames_Listen(OnEvent);
    char origin[256] = {};
    BlaziumGames_PageOrigin(origin, sizeof(origin));
    BlaziumGames_SetRuntime(&g_Client, &g_Host, true, origin);
    BlaziumGames_WatchPicture(&g_Client);
    BlaziumGames_Register(params->m_L);
    dmLogInfo("blazium_games: web bridge registered");
    return dmExtension::RESULT_OK;
}

static dmExtension::Result Update(dmExtension::Params*) {
    g_Client.update();
    return dmExtension::RESULT_OK;
}

static dmExtension::Result Finalize(dmExtension::Params*) {
    g_Client.close();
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

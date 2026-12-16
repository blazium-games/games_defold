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

#include <cstring>

namespace {

blazium::Client* g_Client = 0;
blazium::Host* g_Host = 0;
bool g_Web = false;
char g_Origin[256];
char g_Discord[64];

int PushResult(lua_State* L, const blazium::Result& result) {
    lua_pushstring(L, result.json().c_str());
    return 1;
}

int Dispatch(lua_State* L) {
    const char* table = lua_tostring(L, lua_upvalueindex(1));
    const char* name = lua_tostring(L, lua_upvalueindex(2));
    const char* args = luaL_optstring(L, 1, "{}");
    blazium::CallInput input;
    input.table = table ? table : "";
    input.name = name ? name : "";
    input.args_json = args;
    input.web = g_Web;
    input.origin = g_Origin;
    input.discord_app_id = g_Discord;
    if (g_Client == 0) {
        lua_pushstring(L, "{\"ok\":false,\"error\":{\"code\":\"NO_HOST\",\"message\":\"blazium is not initialized\",\"retryable\":false}}");
        return 1;
    }
    return PushResult(L, g_Client->call(input, g_Host));
}

void RegisterTable(lua_State* L, const char* table) {
    lua_newtable(L);
    for (int i = 0; i < blazium::spec_count(); ++i) {
        const blazium::Spec& spec = blazium::spec_at(i);
        if (std::strcmp(spec.table, table) != 0) {
            continue;
        }
        lua_pushstring(L, spec.table);
        lua_pushstring(L, spec.name);
        lua_pushcclosure(L, Dispatch, 2);
        lua_setfield(L, -2, spec.name);
    }
    lua_setfield(L, -2, table);
}

} // namespace

void BlaziumGames_SetRuntime(blazium::Client* client, blazium::Host* host, bool web) {
    g_Client = client;
    g_Host = host;
    g_Web = web;
}

void BlaziumGames_SetPage(const char* origin, const char* discord_app_id) {
    g_Origin[0] = 0;
    g_Discord[0] = 0;
    if (origin != 0) {
        std::strncpy(g_Origin, origin, sizeof(g_Origin) - 1);
    }
    if (discord_app_id != 0) {
        std::strncpy(g_Discord, discord_app_id, sizeof(g_Discord) - 1);
    }
}

void BlaziumGames_Register(lua_State* L) {
    lua_newtable(L);
    RegisterTable(L, "games");
    RegisterTable(L, "lobby");
    RegisterTable(L, "ice");
    RegisterTable(L, "sapi");
    RegisterTable(L, "service");
    lua_pushstring(L, "blazium");
    lua_pushstring(L, "set_listener");
    lua_pushcclosure(L, Dispatch, 2);
    lua_setfield(L, -2, "set_listener");
    lua_setglobal(L, "blazium");
}

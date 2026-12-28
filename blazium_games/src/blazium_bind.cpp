// Copyright 2020-2026 The Defold Foundation
// Copyright 2014-2020 King
// Copyright 2009-2014 Ragnar Svensson, Christian Murray
// Licensed under the Defold License version 1.0 (the "License"); you may not use
// this file except in compliance with the License.
//
// You may obtain a copy of the License, together with FAQs at
// https://www.defold.com/license

#include "blazium_bind.h"

#include <dmsdk/script/script.h>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <sstream>
#include <string>

namespace {

blazium::Client* g_Client = 0;
blazium::Host* g_Host = 0;
bool g_Web = false;
std::string g_Origin;

dmScript::LuaCallbackInfo* g_Listener = 0;
dmScript::LuaCallbackInfo* g_Running = 0; // the listener that runs now. It is destroyed when it returns, not before

void DropListener() {
    dmScript::LuaCallbackInfo* old = g_Listener;
    g_Listener = 0;
    if (old != 0 && old != g_Running) {
        dmScript::DestroyCallback(old);
    }
    if (g_Client != 0) {
        g_Client->set_listener({});
    }
}

// Calls the function of the game with self, the name of the event and its data as JSON.
void CallListener(const std::string& event, const std::string& json) {
    if (g_Listener == 0 || g_Running != 0) {
        return;
    }
    if (!dmScript::IsCallbackValid(g_Listener) || !dmScript::SetupCallback(g_Listener)) {
        DropListener(); // its script is gone
        return;
    }
    g_Running = g_Listener;
    lua_State* L = dmScript::GetCallbackLuaContext(g_Running);
    lua_pushstring(L, event.c_str());
    lua_pushstring(L, json.c_str());
    dmScript::PCall(L, 3, 0); // logs an error of the script
    dmScript::LuaCallbackInfo* ran = g_Running;
    g_Running = 0;
    dmScript::TeardownCallback(ran);
    if (ran != g_Listener) {
        dmScript::DestroyCallback(ran);
    }
}

std::string EscapeJsonString(const char* s, size_t len) {
    std::string out;
    out.reserve(len + 2);
    out += '"';
    for (size_t i = 0; i < len; ++i) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        switch (c) {
        case '\\': out += "\\\\"; break;
        case '"': out += "\\\""; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        case '\0': break;
        default:
            if (c < 0x20) {
                char buf[8];
                std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned int>(c));
                out += buf;
            } else {
                out += static_cast<char>(c);
            }
            break;
        }
    }
    out += '"';
    return out;
}

std::string LuaValueToJson(lua_State* L, int index, int depth);

bool IsLuaArray(lua_State* L, int abs_index, size_t& max_index) {
    max_index = 0;
    size_t count = 0;
    lua_pushnil(L);
    while (lua_next(L, abs_index) != 0) {
        const int key_type = lua_type(L, -2);
        if (key_type != LUA_TNUMBER) {
            lua_pop(L, 2);
            return false;
        }
        const double num = lua_tonumber(L, -2);
        if (num < 1 || std::floor(num) != num) {
            lua_pop(L, 2);
            return false;
        }
        const size_t idx = static_cast<size_t>(num);
        if (idx > max_index) {
            max_index = idx;
        }
        ++count;
        lua_pop(L, 1);
    }
    return count > 0 && count == max_index;
}

std::string LuaTableToJson(lua_State* L, int index, int depth) {
    if (depth > 8) {
        return "{}";
    }
    const int abs_index = index < 0 ? (lua_gettop(L) + index + 1) : index;
    size_t array_len = 0;
    if (IsLuaArray(L, abs_index, array_len)) {
        std::ostringstream out;
        out << '[';
        for (size_t i = 1; i <= array_len; ++i) {
            if (i > 1) out << ',';
            lua_rawgeti(L, abs_index, static_cast<int>(i));
            out << LuaValueToJson(L, -1, depth + 1);
            lua_pop(L, 1);
        }
        out << ']';
        return out.str();
    }
    std::ostringstream out;
    out << '{';
    bool first = true;
    lua_pushnil(L);
    while (lua_next(L, abs_index) != 0) {
        const int key_type = lua_type(L, -2);
        const int val_type = lua_type(L, -1);
        if ((key_type == LUA_TSTRING || key_type == LUA_TNUMBER) && val_type != LUA_TNIL && val_type != LUA_TFUNCTION) {
            std::string key;
            if (key_type == LUA_TSTRING) {
                size_t klen = 0;
                const char* ks = lua_tolstring(L, -2, &klen);
                key = EscapeJsonString(ks ? ks : "", klen);
            } else {
                lua_pushvalue(L, -2);
                size_t klen = 0;
                const char* ks = lua_tolstring(L, -1, &klen);
                key = EscapeJsonString(ks ? ks : "", klen);
                lua_pop(L, 1);
            }
            if (!first) out << ',';
            first = false;
            out << key << ':' << LuaValueToJson(L, -1, depth + 1);
        }
        lua_pop(L, 1);
    }
    out << '}';
    return out.str();
}

std::string LuaValueToJson(lua_State* L, int index, int depth) {
    const int t = lua_type(L, index);
    switch (t) {
    case LUA_TNIL:
    case LUA_TNONE:
        return "null";
    case LUA_TBOOLEAN:
        return lua_toboolean(L, index) ? "true" : "false";
    case LUA_TNUMBER: {
        const double v = lua_tonumber(L, index);
        if (!std::isfinite(v)) {
            return "null";
        }
        if (std::floor(v) == v && std::fabs(v) < 9007199254740992.0) {
            return std::to_string(static_cast<long long>(v));
        }
        std::ostringstream ss;
        ss << v;
        return ss.str();
    }
    case LUA_TSTRING: {
        size_t len = 0;
        const char* s = lua_tolstring(L, index, &len);
        return EscapeJsonString(s ? s : "", len);
    }
    case LUA_TTABLE:
        return LuaTableToJson(L, index, depth);
    default:
        return "null";
    }
}

std::string EncodeLuaArgs(lua_State* L, const char* name) {
    const int top = lua_gettop(L);
    if (top <= 0 || lua_type(L, 1) == LUA_TNIL) {
        return "{}";
    }
    const int t1 = lua_type(L, 1);
    if (t1 == LUA_TTABLE) {
        return LuaTableToJson(L, 1, 0);
    }
    if (t1 == LUA_TBOOLEAN && name != 0 && std::strcmp(name, "set_consent") == 0) {
        return lua_toboolean(L, 1) ? "{\"analytics\":true}" : "{\"analytics\":false}";
    }
    if (t1 == LUA_TNUMBER && name != 0 && std::strcmp(name, "result") == 0) {
        return std::string("{\"id\":") + LuaValueToJson(L, 1, 0) + "}";
    }
    if (t1 == LUA_TNUMBER && name != 0 &&
        (std::strcmp(name, "boot_ok") == 0 || std::strcmp(name, "first_input") == 0)) {
        const double v = lua_tonumber(L, 1);
        const long long ms = std::isfinite(v) ? static_cast<long long>(v) : 0;
        return std::string("{\"ms\":") + std::to_string(ms) + "}";
    }
    if (t1 == LUA_TSTRING) {
        size_t len = 0;
        const char* s = lua_tolstring(L, 1, &len);
        std::string text(s ? s : "", len);
        // Two-argument convenience calls: track("boss_killed", { boss = "dragon" }),
        // queue_event("boss_killed", { ... }), record_event("boss_killed", { ... }), screen("shop", { tab = "gems" }).
        if (top >= 2 && lua_type(L, 2) == LUA_TTABLE && name != 0) {
            if (std::strcmp(name, "track") == 0 || std::strcmp(name, "queue_event") == 0 ||
                std::strcmp(name, "record_event") == 0) {
                return std::string("{\"name\":") + EscapeJsonString(text.c_str(), text.size()) +
                       ",\"fields\":" + LuaTableToJson(L, 2, 0) + "}";
            }
            if (std::strcmp(name, "screen") == 0) {
                return std::string("{\"screen\":") + EscapeJsonString(text.c_str(), text.size()) +
                       ",\"fields\":" + LuaTableToJson(L, 2, 0) + "}";
            }
        }
        // Single string convenience calls when not raw JSON text.
        const bool looks_json = !text.empty() && text[0] == '{';
        if (!looks_json && name != 0) {
            if (std::strcmp(name, "set_player_group") == 0) {
                return std::string("{\"group\":") + EscapeJsonString(text.c_str(), text.size()) + "}";
            }
            if (std::strcmp(name, "screen") == 0) {
                return std::string("{\"screen\":") + EscapeJsonString(text.c_str(), text.size()) + "}";
            }
            if (std::strcmp(name, "track") == 0 || std::strcmp(name, "queue_event") == 0 ||
                std::strcmp(name, "record_event") == 0) {
                return std::string("{\"name\":") + EscapeJsonString(text.c_str(), text.size()) + "}";
            }
        }
        return text.empty() ? "{}" : text;
    }
    return "{}";
}

int PushResult(lua_State* L, const blazium::Result& result) {
    lua_pushstring(L, result.json().c_str());
    return 1;
}

int Dispatch(lua_State* L) {
    const char* table = lua_tostring(L, lua_upvalueindex(1));
    const char* name = lua_tostring(L, lua_upvalueindex(2));
    blazium::CallInput input;
    input.table = table ? table : "";
    input.name = name ? name : "";
    input.args_json = EncodeLuaArgs(L, name);
    input.web = g_Web;
    input.origin = g_Origin;
    if (g_Client == 0) {
        lua_pushstring(L, "{\"ok\":false,\"error\":{\"code\":\"NO_HOST\",\"message\":\"blazium is not initialized\",\"retryable\":false}}");
        return 1;
    }
    return PushResult(L, g_Client->call(input, g_Host));
}

// set_listener(function(self, event, data) ... end). nil takes the listener away.
int SetListener(lua_State* L) {
    const int type = lua_type(L, 1);
    blazium::Result result;
    if (g_Client == 0) {
        result.code = "NO_HOST";
        result.message = "blazium is not initialized";
    } else if (type != LUA_TFUNCTION && type != LUA_TNIL && type != LUA_TNONE) {
        result.code = "BAD_REQUEST";
        result.message = "set_listener takes a function, or nil";
    } else {
        DropListener();
        if (type == LUA_TFUNCTION) {
            g_Listener = dmScript::CreateCallback(L, 1);
        }
        if (g_Listener != 0) {
            g_Client->set_listener(CallListener);
        }
        result.ok = type != LUA_TFUNCTION || g_Listener != 0;
        if (!result.ok) {
            result.code = "BAD_REQUEST";
            result.message = "call set_listener from a script";
        }
    }
    return PushResult(L, result);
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

void BlaziumGames_SetRuntime(blazium::Client* client, blazium::Host* host, bool web, const char* page_origin) {
    if (client != g_Client) {
        DropListener();
    }
    g_Client = client;
    g_Host = host;
    g_Web = web;
    g_Origin = web && page_origin ? page_origin : "";
}

void BlaziumGames_Register(lua_State* L) {
    lua_newtable(L);
    RegisterTable(L, "games");
    RegisterTable(L, "lobby");
    RegisterTable(L, "ice");
    RegisterTable(L, "sapi");
    RegisterTable(L, "service");
    lua_pushcclosure(L, SetListener, 0);
    lua_setfield(L, -2, "set_listener");
    lua_setglobal(L, "blazium");
}

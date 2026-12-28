#pragma once

// Minimal Lua 5.1 C API shim for standalone CMake unit testing of blazium_bind.cpp
// without requiring a local copy of the Defold SDK.

#include <cstddef>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <vector>

#define LUA_TNONE (-1)
#define LUA_TNIL 0
#define LUA_TBOOLEAN 1
#define LUA_TNUMBER 3
#define LUA_TSTRING 4
#define LUA_TTABLE 5
#define LUA_TFUNCTION 6

struct lua_State;
using lua_CFunction = int (*)(lua_State*);

struct MockLuaValue {
    int type = LUA_TNIL;
    bool boolean = false;
    double number = 0.0;
    std::string str;
    struct Table {
        std::vector<std::pair<MockLuaValue, MockLuaValue>> entries;
        MockLuaValue* find(const std::string& key) {
            for (auto& kv : entries) {
                if (kv.first.type == LUA_TSTRING && kv.first.str == key) return &kv.second;
            }
            return nullptr;
        }
        MockLuaValue* find_index(int idx) {
            for (auto& kv : entries) {
                if (kv.first.type == LUA_TNUMBER && static_cast<int>(kv.first.number) == idx) return &kv.second;
            }
            return nullptr;
        }
        void set(const MockLuaValue& k, const MockLuaValue& v) {
            for (auto& kv : entries) {
                if (kv.first.type == k.type &&
                    ((k.type == LUA_TSTRING && kv.first.str == k.str) ||
                     (k.type == LUA_TNUMBER && kv.first.number == k.number))) {
                    kv.second = v;
                    return;
                }
            }
            entries.emplace_back(k, v);
        }
    };
    std::shared_ptr<Table> table;
    lua_CFunction fn = nullptr;
    std::vector<MockLuaValue> upvalues;

    static MockLuaValue make_nil() { return MockLuaValue{}; }
    static MockLuaValue make_bool(bool b) { MockLuaValue v; v.type = LUA_TBOOLEAN; v.boolean = b; return v; }
    static MockLuaValue make_num(double d) { MockLuaValue v; v.type = LUA_TNUMBER; v.number = d; return v; }
    static MockLuaValue make_str(const std::string& s) { MockLuaValue v; v.type = LUA_TSTRING; v.str = s; return v; }
    static MockLuaValue make_table() { MockLuaValue v; v.type = LUA_TTABLE; v.table = std::make_shared<Table>(); return v; }
};

struct lua_State {
    std::vector<MockLuaValue> stack;
    std::vector<MockLuaValue> current_upvalues;
    std::map<std::string, MockLuaValue> globals;
    // Key -> iterator cursor for lua_next
    std::map<const MockLuaValue::Table*, size_t> iter_pos;
};

inline int lua_upvalueindex(int i) { return -10000 - i; }

inline MockLuaValue* mock_slot(lua_State* L, int idx) {
    if (idx <= -10001) {
        const size_t u = static_cast<size_t>(-10000 - idx - 1);
        return u < L->current_upvalues.size() ? &L->current_upvalues[u] : nullptr;
    }
    if (idx < 0) {
        const int pos = static_cast<int>(L->stack.size()) + idx;
        return (pos >= 0 && pos < static_cast<int>(L->stack.size())) ? &L->stack[static_cast<size_t>(pos)] : nullptr;
    }
    if (idx >= 1 && idx <= static_cast<int>(L->stack.size())) {
        return &L->stack[static_cast<size_t>(idx - 1)];
    }
    return nullptr;
}

inline int lua_gettop(lua_State* L) { return static_cast<int>(L->stack.size()); }
inline int lua_type(lua_State* L, int idx) {
    MockLuaValue* v = mock_slot(L, idx);
    return v ? v->type : LUA_TNONE;
}
inline int lua_toboolean(lua_State* L, int idx) {
    MockLuaValue* v = mock_slot(L, idx);
    if (!v || v->type == LUA_TNIL) return 0;
    if (v->type == LUA_TBOOLEAN) return v->boolean ? 1 : 0;
    return 1;
}
inline double lua_tonumber(lua_State* L, int idx) {
    MockLuaValue* v = mock_slot(L, idx);
    return (v && v->type == LUA_TNUMBER) ? v->number : 0.0;
}
inline const char* lua_tolstring(lua_State* L, int idx, size_t* len) {
    MockLuaValue* v = mock_slot(L, idx);
    if (!v) return nullptr;
    if (v->type == LUA_TNUMBER) {
        v->str = std::to_string(static_cast<long long>(v->number));
        v->type = LUA_TSTRING;
    }
    if (v->type != LUA_TSTRING) return nullptr;
    if (len) *len = v->str.size();
    return v->str.c_str();
}
inline const char* lua_tostring(lua_State* L, int idx) { return lua_tolstring(L, idx, nullptr); }
inline void lua_pushnil(lua_State* L) { L->stack.push_back(MockLuaValue::make_nil()); }
inline void lua_pushstring(lua_State* L, const char* s) { L->stack.push_back(MockLuaValue::make_str(s ? s : "")); }
inline void lua_pushvalue(lua_State* L, int idx) {
    MockLuaValue* v = mock_slot(L, idx);
    L->stack.push_back(v ? *v : MockLuaValue::make_nil());
}
inline void lua_pop(lua_State* L, int n) {
    while (n-- > 0 && !L->stack.empty()) L->stack.pop_back();
}
inline void lua_newtable(lua_State* L) { L->stack.push_back(MockLuaValue::make_table()); }
inline void lua_pushcclosure(lua_State* L, lua_CFunction fn, int n) {
    MockLuaValue v;
    v.type = LUA_TFUNCTION;
    v.fn = fn;
    const size_t start = L->stack.size() - static_cast<size_t>(n);
    for (size_t i = start; i < L->stack.size(); ++i) v.upvalues.push_back(L->stack[i]);
    L->stack.resize(start);
    L->stack.push_back(std::move(v));
}
inline void lua_setfield(lua_State* L, int idx, const char* k) {
    MockLuaValue* tbl = mock_slot(L, idx);
    MockLuaValue val = L->stack.back();
    if (tbl && tbl->type == LUA_TTABLE && tbl->table) {
        tbl->table->set(MockLuaValue::make_str(k), val);
    }
    L->stack.pop_back();
}
inline void lua_setglobal(lua_State* L, const char* name) {
    L->globals[name] = L->stack.back();
    L->stack.pop_back();
}
inline void lua_rawgeti(lua_State* L, int idx, int n) {
    MockLuaValue* tbl = mock_slot(L, idx);
    if (tbl && tbl->type == LUA_TTABLE && tbl->table) {
        if (MockLuaValue* found = tbl->table->find_index(n)) {
            L->stack.push_back(*found);
            return;
        }
    }
    lua_pushnil(L);
}
inline int lua_next(lua_State* L, int idx) {
    MockLuaValue key = L->stack.back();
    L->stack.pop_back();
    MockLuaValue* tbl = mock_slot(L, idx);
    if (!tbl || tbl->type != LUA_TTABLE || !tbl->table) return 0;
    size_t pos = 0;
    if (key.type == LUA_TNIL) {
        pos = 0;
    } else {
        pos = L->iter_pos[tbl->table.get()];
    }
    if (pos >= tbl->table->entries.size()) {
        L->iter_pos.erase(tbl->table.get());
        return 0;
    }
    L->iter_pos[tbl->table.get()] = pos + 1;
    L->stack.push_back(tbl->table->entries[pos].first);
    L->stack.push_back(tbl->table->entries[pos].second);
    return 1;
}

// The callback functions of the Defold SDK. An error in a script is not part of this shim.
inline int mock_callbacks = 0; // how many callbacks are alive
namespace dmScript {
struct LuaCallbackInfo {
    lua_State* L = nullptr;
    MockLuaValue fn;
    bool valid = true;
};
inline LuaCallbackInfo* CreateCallback(lua_State* L, int index) {
    MockLuaValue* v = mock_slot(L, index);
    if (!v || v->type != LUA_TFUNCTION) return nullptr;
    ++mock_callbacks;
    LuaCallbackInfo* out = new LuaCallbackInfo;
    out->L = L;
    out->fn = *v;
    return out;
}
inline bool IsCallbackValid(LuaCallbackInfo* c) { return c != nullptr && c->valid; }
inline void DestroyCallback(LuaCallbackInfo* c) {
    --mock_callbacks;
    delete c;
}
inline lua_State* GetCallbackLuaContext(LuaCallbackInfo* c) { return c->L; }
inline bool SetupCallback(LuaCallbackInfo* c) {
    c->L->stack.push_back(c->fn);
    c->L->stack.push_back(MockLuaValue::make_str("self"));
    return true;
}
inline void TeardownCallback(LuaCallbackInfo*) {}
inline int PCall(lua_State* L, int nargs, int) {
    const size_t at = L->stack.size() - static_cast<size_t>(nargs) - 1;
    const MockLuaValue fn = L->stack[at];
    std::vector<MockLuaValue> below(L->stack.begin(), L->stack.begin() + static_cast<std::ptrdiff_t>(at));
    L->stack.erase(L->stack.begin(), L->stack.begin() + static_cast<std::ptrdiff_t>(at) + 1);
    const std::vector<MockLuaValue> upvalues = L->current_upvalues;
    L->current_upvalues = fn.upvalues;
    fn.fn(L);
    L->current_upvalues = upvalues;
    L->stack = below;
    return 0;
}
} // namespace dmScript

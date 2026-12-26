// Copyright 2020-2026 The Defold Foundation
// Copyright 2014-2020 King
// Copyright 2009-2014 Ragnar Svensson, Christian Murray
// Licensed under the Defold License version 1.0 (the "License"); you may not use
// this file except in compliance with the License.
//
// You may obtain a copy of the License, together with FAQs at
// https://www.defold.com/license

#pragma once

#include "core/blazium_api.hpp"

struct lua_State;

void BlaziumGames_SetRuntime(blazium::Client* client, blazium::Host* host, bool web);
void BlaziumGames_SetPage(const char* origin, const char* discord_app_id);
void BlaziumGames_Register(lua_State* L);

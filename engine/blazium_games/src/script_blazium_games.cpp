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

static blazium::Client g_Client;
static int g_Ready = 0;

static dmExtension::Result Initialize(dmExtension::Params* params) {
    BlaziumGames_SetRuntime(&g_Client, 0, false);
    BlaziumGames_Register(params->m_L);
    g_Ready = 1;
    dmLogInfo("blazium_games: registered");
    return dmExtension::RESULT_OK;
}

static dmExtension::Result Finalize(dmExtension::Params*) {
    BlaziumGames_SetRuntime(0, 0, false);
    g_Ready = 0;
    return dmExtension::RESULT_OK;
}

static dmExtension::Result RegisterExtension(dmExtension::HExtension extension) {
    dmExtension::SetInitializeFn(extension, Initialize);
    dmExtension::SetFinalizeFn(extension, Finalize);
    return dmExtension::RESULT_OK;
}

DM_DECLARE_EXTENSION(BlaziumGamesExt, RegisterExtension, 0)

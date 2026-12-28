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

// The connection to the lobby on desktop and phones. A thread does the work, so the game never waits.
blazium::LobbySocket* BlaziumGames_LobbySocket();
// Call it once when the game ends.
void BlaziumGames_StopLobbySocket();

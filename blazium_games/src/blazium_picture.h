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

#include <dmsdk/extension/extension.hpp>

// Call this where the extension sets its other functions.
void BlaziumGames_RegisterPicture(dmExtension::HExtension extension);
// Lets the client ask for a picture of the game. 0 ends it.
void BlaziumGames_WatchPicture(blazium::Client* client);

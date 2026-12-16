// Copyright 2020-2026 The Defold Foundation
// Copyright 2014-2020 King
// Copyright 2009-2014 Ragnar Svensson, Christian Murray
// Licensed under the Defold License version 1.0 (the "License"); you may not use
// this file except in compliance with the License.
//
// You may obtain a copy of the License, together with FAQs at
// https://www.defold.com/license

#include <dmsdk/sdk.h>

static dmExtension::Result RegisterNull(dmExtension::HExtension) {
    return dmExtension::RESULT_OK;
}

DM_DECLARE_EXTENSION(BlaziumGamesExt, RegisterNull, 0)

// Copyright 2020-2026 The Defold Foundation
// Copyright 2014-2020 King
// Copyright 2009-2014 Ragnar Svensson, Christian Murray
// Licensed under the Defold License version 1.0 (the "License"); you may not use
// this file except in compliance with the License.
//
// You may obtain a copy of the License, together with FAQs at
// https://www.defold.com/license

// Reads the picture of the game for a bug report, after a frame was drawn and only when the game asked for it.

#include "blazium_bind.h"

#include <dmsdk/extension/extension.hpp>
#include <dmsdk/graphics/graphics.h>

#include <vector>

static blazium::Client* g_PictureClient = 0;

static dmExtension::Result AfterRender(dmExtension::Params*) {
    if (g_PictureClient == 0 || !g_PictureClient->picture_wanted()) {
        return dmExtension::RESULT_OK;
    }
    dmGraphics::HContext context = dmGraphics::GetInstalledContext();
    const uint32_t width = context ? dmGraphics::GetWindowWidth(context) : 0;
    const uint32_t height = context ? dmGraphics::GetWindowHeight(context) : 0;
    std::vector<uint8_t> pixels;
    if (width > 0 && height > 0 && width <= 16384 && height <= 16384) {
        pixels.resize(static_cast<size_t>(width) * height * 4);
        dmGraphics::ReadPixels(context, 0, 0, width, height, pixels.data(), static_cast<uint32_t>(pixels.size()));
        bool empty = true; // an adapter that cannot read leaves the buffer as it was
        for (size_t i = 0; empty && i < pixels.size(); ++i) {
            empty = pixels[i] == 0;
        }
        if (empty) {
            pixels.clear();
        }
    }
    g_PictureClient->take_picture(pixels.empty() ? 0 : pixels.data(), static_cast<int>(width), static_cast<int>(height));
    return dmExtension::RESULT_OK;
}

void BlaziumGames_WatchPicture(blazium::Client* client) {
    static bool registered = false;
    g_PictureClient = client;
    if (client != 0 && !registered) {
        registered = dmExtension::RegisterCallback(dmExtension::CALLBACK_POST_RENDER, AfterRender);
    }
    if (client != 0) {
        client->set_can_take_picture(registered);
    }
}

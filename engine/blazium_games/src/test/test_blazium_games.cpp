// Copyright 2020-2026 The Defold Foundation
// Copyright 2014-2020 King
// Copyright 2009-2014 Ragnar Svensson, Christian Murray
// Licensed under the Defold License version 1.0 (the "License"); you may not use
// this file except in compliance with the License.
//
// You may obtain a copy of the License, together with FAQs at
// https://www.defold.com/license

#define JC_TEST_IMPLEMENTATION
#include <jc_test/jc_test.h>

#include <string>

#include "core/blazium_api.hpp"

TEST(blazium_games, RegistryIsComplete) {
    ASSERT_TRUE(blazium::registry_complete());
    ASSERT_TRUE(blazium::find_spec("secrets", "get") == 0);
    ASSERT_TRUE(blazium::find_spec("data", "global") == 0);
}

TEST(blazium_games, WebRefusesDesktopOnlyCalls) {
    class Host : public blazium::Host {
    public:
        bool has_blazium() const override { return true; }
        blazium::Result godot_call(const std::string&, const std::string&) override {
            blazium::Result result;
            result.ok = true;
            result.data_json = "{}";
            return result;
        }
        blazium::Result post_token(const std::string&, const std::string&) override {
            blazium::Result result;
            result.ok = true;
            result.data_json = "{\"token\":\"t\",\"expires_in\":60}";
            return result;
        }
    } host;
    blazium::Client client;
    blazium::CallInput input;
    input.web = true;
    input.origin = "https://game.play.blazium.online";
    input.table = "games";
    input.name = "unlock_achievement";
    ASSERT_EQ(std::string("NOT_SUPPORTED"), client.call(input, &host).code);
    input.name = "init";
    ASSERT_TRUE(client.call(input, &host).ok);
}

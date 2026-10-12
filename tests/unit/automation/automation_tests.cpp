// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "automation/api.h"
#include "automation/lua/lua_host.h"
#include "automation/remote/dispatch.h"
#include "cores/registry.h"

#include <nlohmann/json.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <string>
#include <vector>

using namespace vitrine;
using Catch::Matchers::ContainsSubstring;

namespace {

struct Rig {
  host::Session session{*cores::find_core("testcore"), emu::SettingsValues(cores::find_core("testcore")->sync_schema()),
                        emu::SettingsValues(cores::find_core("testcore")->settings_schema())};
  host::InputChain input{session.controller()};
  automation::Api api{session, input};
  std::vector<std::string> log;

  // Runs frames the way vitrine-cli does for a script.
  int run_script(automation::LuaHost& lua, int max_frames) {
    int frames = 0;
    while (lua.running() && frames < max_frames) {
      lua.tick();
      if (!lua.running()) {
        break;
      }
      lua.before_frame();
      session.run_frame(input.latch_overrides_only());
      ++frames;
      lua.after_frame();
    }
    return frames;
  }
};

} // namespace

TEST_CASE("Lua frameadvance runs in lockstep with the emulator", "[automation][lua]") {
  Rig rig;
  automation::LuaHost lua(rig.api, [&](std::string_view l) { rig.log.emplace_back(l); });
  lua.start_source(R"(
    for i = 1, 10 do
      console.log(emu.framecount())
      emu.frameadvance()
    end
  )");
  CHECK(rig.run_script(lua, 100) == 10);
  REQUIRE(rig.log.size() == 10);
  CHECK(rig.log.front() == "0");
  CHECK(rig.log.back() == "9");
  CHECK_FALSE(lua.running());
  CHECK(lua.exit_code() == std::nullopt);
}

TEST_CASE("Lua joypad.set reaches the core for exactly one frame", "[automation][lua]") {
  Rig rig;
  automation::LuaHost lua(rig.api, [](std::string_view) {});
  lua.start_source(R"(
    joypad.set({["P1 Fire"] = true})
    emu.frameadvance()
    assert(joypad.get()["P1 Fire"] == true)
    emu.frameadvance()
    assert(joypad.get()["P1 Fire"] == false)
    client.exit(3)
  )");
  rig.run_script(lua, 10);
  CHECK(lua.exit_code() == 3);
}

TEST_CASE("Lua event callbacks keep a finished script alive and cannot yield", "[automation][lua]") {
  Rig rig;
  automation::LuaHost lua(rig.api, [&](std::string_view l) { rig.log.emplace_back(l); });
  lua.start_source(R"(
    local n = 0
    event.onframeend(function()
      n = n + 1
      if n == 5 then event.unregisterbyname("count") end
    end, "count")
  )");
  CHECK(lua.running());  // main body returned, a callback remains
  CHECK(rig.run_script(lua, 100) == 5);
  CHECK_FALSE(lua.running());

  automation::LuaHost bad(rig.api, [&](std::string_view l) { rig.log.emplace_back(l); });
  bad.start_source("event.onframeend(function() emu.frameadvance() end)");
  rig.run_script(bad, 3);
  CHECK(bad.exit_code() == 1);  // yielding from a callback is an error
}

TEST_CASE("Lua errors stop the script with a message", "[automation][lua]") {
  Rig rig;
  automation::LuaHost lua(rig.api, [&](std::string_view l) { rig.log.emplace_back(l); });
  lua.start_source("emu.frameadvance()\nmemory.read_u8(1, 'NoSuchDomain')");
  rig.run_script(lua, 10);
  CHECK(lua.exit_code() == 1);
  REQUIRE_FALSE(rig.log.empty());
  CHECK_THAT(rig.log.back(), ContainsSubstring("NoSuchDomain"));
  CHECK_THROWS(lua.start_source("this is not lua"));
}

TEST_CASE("Remote dispatch maps methods onto the Api", "[automation][remote]") {
  Rig rig;
  const automation::RemoteHost host{
      [&](std::uint64_t n) {
        for (std::uint64_t i = 0; i < n; ++i) {
          rig.session.run_frame(rig.input.latch_overrides_only());
        }
        return rig.session.digest();
      },
      [](int) {},
  };
  const auto call = [&](const nlohmann::json& request, std::vector<std::vector<std::uint8_t>> attachments = {}) {
    automation::RemoteMessage msg{request.dump(), std::move(attachments)};
    auto response = automation::dispatch(msg, rig.api, host);
    return std::make_pair(nlohmann::json::parse(response.json), response.attachments);
  };

  auto [adv, _] = call({{"id", 1}, {"method", "emu.frame_advance"}, {"params", {{"n", 12}}}});
  CHECK(adv["id"] == 1);
  CHECK(adv["result"]["frame"] == 12);

  auto [w, w_att] = call({{"id", 2}, {"method", "memory.write"}, {"params", {{"domain", "RAM"}, {"address", 8}}}},
                         {{7, 8, 9}});
  CHECK_FALSE(w.contains("error"));
  auto [r, r_att] = call({{"id", 3}, {"method", "memory.read"}, {"params", {{"domain", "RAM"}, {"address", 8}, {"length", 3}}}});
  REQUIRE(r_att.size() == 1);
  CHECK(r_att[0] == std::vector<std::uint8_t>{7, 8, 9});

  auto [bad, bad_att] = call({{"id", 4}, {"method", "memory.read"}, {"params", {{"domain", "RAM"}, {"address", 1u << 30}, {"length", 4}}}});
  CHECK_THAT(bad["error"].get<std::string>(), ContainsSubstring("past the end"));

  auto [unknown, u_att] = call({{"id", 5}, {"method", "nope"}});
  CHECK(unknown["id"] == 5);
  CHECK_THAT(unknown["error"].get<std::string>(), ContainsSubstring("unknown method"));

  auto [garbage, g_att] = call(nlohmann::json("not an object"));
  CHECK(garbage.contains("error"));
}

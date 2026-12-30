// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "automation/api.h"
#include "automation/lua/lua_host.h"
#include "automation/remote/dispatch.h"
#include "cores/registry.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <nlohmann/json.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <cstdio>
#include <filesystem>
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

  // but a callback may end the script, and that is no error
  rig.log.clear();
  automation::LuaHost ends(rig.api, [&](std::string_view l) { rig.log.emplace_back(l); });
  ends.start_source(R"(
    local n = 0
    event.onframestart(function() event.unregisterbyname("once") end, "once")
    event.onframestart(function()
      n = n + 1
      if n == 4 then client.exit(7) end
    end)
    while true do emu.frameadvance() end
  )");
  rig.run_script(ends, 100);
  CHECK(ends.exit_code() == 7);
  CHECK_FALSE(ends.running());
  CHECK(rig.log.empty());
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

TEST_CASE("Lua memory callbacks (BizHawk's event.onmemory*) run as the machine executes and writes", "[automation][lua][debugger]") {
  static host::FirmwareManager fw({}, std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  const auto* f = cores::find_core("zxspectrum");
  REQUIRE(f != nullptr);
  emu::SettingsValues sync(f->sync_schema());
  sync.set("machine", std::string("ZXSpectrum48"));
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  host::Session session(*f, sync, emu::SettingsValues(f->settings_schema()), o);
  host::InputChain input{session.controller()};
  automation::Api api{session, input};
  std::vector<std::string> log;
  automation::LuaHost lua(api, [&](std::string_view l) { log.emplace_back(l); });
  // the 48K ROM's interrupt handler (&0038) runs every frame and counts FRAMES (&5C78)
  lua.start_source(R"(
    irq = 0
    writes = 0
    local id = event.onmemoryexecute(function(a) irq = irq + 1 end, 0x0038, "irq")
    event.onmemorywrite(function(a) writes = writes + 1 end, 0x5C78, "frames")
    for i = 1, 100 do emu.frameadvance() end
    console.log(string.format("irq %d writes %d", irq, writes))
    event.unregisterbyid(id)
    event.unregisterbyname("frames")
    local before_irq, before_writes = irq, writes
    for i = 1, 10 do emu.frameadvance() end
    console.log(string.format("after %d %d", irq - before_irq, writes - before_writes))
    client.exit(0)
  )");
  for (int frames = 0; lua.running() && frames < 200; ++frames) {
    lua.tick();
    if (!lua.running()) {
      break;
    }
    lua.before_frame();
    session.run_frame(input.latch_overrides_only());
    lua.after_frame();
  }
  REQUIRE(log.size() >= 2);
  int irq = 0, writes = 0;
  REQUIRE(std::sscanf(log[0].c_str(), "irq %d writes %d", &irq, &writes) == 2);
  // the ROM's memory test runs its first ~80 frames with interrupts off; from then, one a frame
  CHECK(irq >= 10);
  CHECK(writes >= irq);  // FRAMES is written by every interrupt (and cleared once at the start)
  CHECK(log[1] == "after 0 0");
}

TEST_CASE("Remote debug methods step through the machine mid-frame", "[automation][remote][debugger]") {
  static host::FirmwareManager fw({}, std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  const auto* f = cores::find_core("zxspectrum");
  REQUIRE(f != nullptr);
  emu::SettingsValues sync(f->sync_schema());
  sync.set("machine", std::string("ZXSpectrum48"));
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  host::Session session(*f, sync, emu::SettingsValues(f->settings_schema()), o);
  host::InputChain input{session.controller()};
  automation::Api api{session, input};
  const automation::RemoteHost host{
      [&](std::uint64_t n) {
        for (std::uint64_t i = 0; i < n; ++i) {
          session.run_frame(input.latch_overrides_only());
        }
        return session.digest();
      },
      [](int) {},
  };
  const auto call = [&](const nlohmann::json& request) {
    automation::RemoteMessage msg{request.dump(), {}};
    return nlohmann::json::parse(automation::dispatch(msg, api, host).json);
  };
  // past the ROM's start-up, then a loop at 8000: DI; LD A,0; INC A; LD (9000),A; CALL 8010; JR -9; 8010: NOP; RET
  call({{"id", 1}, {"method", "emu.frame_advance"}, {"params", {{"n", 60}}}});
  const std::vector<std::uint8_t> code = {0xF3, 0x3E, 0x00, 0x3C, 0x32, 0x00, 0x90, 0xCD, 0x10, 0x80, 0x18, 0xF7};
  api.write("System Bus", 0x8000, code);
  api.write("System Bus", 0x8010, std::vector<std::uint8_t>{0x00, 0xC9});
  call({{"id", 2}, {"method", "emu.set_register"}, {"params", {{"name", "SP"}, {"value", 0xA000}}}});
  call({{"id", 3}, {"method", "emu.set_register"}, {"params", {{"name", "PC"}, {"value", 0x8000}}}});

  auto added = call({{"id", 4}, {"method", "debug.add_breakpoint"}, {"params", {{"kind", "execute"}, {"address", 0x8010}}}});
  CHECK_FALSE(added.contains("error"));
  auto resumed = call({{"id", 5}, {"method", "debug.resume"}, {"params", {{"max_frames", 5}}}});
  CHECK(resumed["result"]["stopped"] == true);
  CHECK(resumed["result"]["reason"] == "Breakpoint at 8010");
  auto regs = call({{"id", 6}, {"method", "emu.registers"}});
  CHECK(regs["result"]["PC"] == 0x8010);
  call({{"id", 7}, {"method", "debug.clear_breakpoints"}});
  auto out = call({{"id", 8}, {"method", "debug.step"}, {"params", {{"how", "out"}}}});
  CHECK(out["result"]["reason"] == "Step out");
  regs = call({{"id", 9}, {"method", "emu.registers"}});
  CHECK(regs["result"]["PC"] == 0x800A);
  auto listing = call({{"id", 10}, {"method", "debug.disassemble"}, {"params", {{"address", 0x8000}, {"count", 3}}}});
  REQUIRE(listing["result"].size() == 3);
  CHECK(listing["result"][0]["text"] == "DI");
  auto bad = call({{"id", 11}, {"method", "debug.add_breakpoint"}, {"params", {{"kind", "sideways"}, {"address", 1}}}});
  CHECK(bad.contains("error"));
}


TEST_CASE("Remote timeline methods go back, play on and save a movie", "[automation][remote][timeline]") {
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
  const auto call = [&](const char* method, const nlohmann::json& params = nlohmann::json::object()) {
    const nlohmann::json request{{"id", 1}, {"method", method}, {"params", params}};
    return nlohmann::json::parse(automation::dispatch({request.dump(), {}}, rig.api, host).json);
  };
  CHECK_THAT(call("timeline.status")["error"].get<std::string>(), ContainsSubstring("timeline.enable"));
  call("timeline.enable");
  call("emu.frame_advance", {{"n", 200}});
  CHECK_FALSE(call("timeline.go_to", {{"take", 0}, {"frame", 80}}).contains("error"));
  call("emu.frame_advance", {{"n", 100}});
  const auto status = call("timeline.status")["result"];
  CHECK(status["now"] == nlohmann::json{{"take", 1}, {"frame", 180}});
  REQUIRE(status["takes"].size() == 2);
  CHECK(status["takes"][0]["end"] == 200);
  CHECK(status["takes"][1]["parent"] == nlohmann::json{{"take", 0}, {"frame", 80}});

  const auto path = std::filesystem::temp_directory_path() / "vitrine-timeline-test.vtm";
  const auto saved = call("timeline.save_movie", {{"path", path.string()},
                                                  {"from", {{"take", 0}, {"frame", 50}}},
                                                  {"to", {{"take", 1}, {"frame", 180}}}});
  CHECK_FALSE(saved.contains("error"));
  CHECK(host::Movie::load(path).frames.size() == 130);
  std::filesystem::remove(path);
}

TEST_CASE("Lua goes back along the timeline", "[automation][lua][timeline]") {
  Rig rig;
  automation::LuaHost lua(rig.api, [&](std::string_view l) { rig.log.emplace_back(l); });
  lua.start_source(R"(
    timeline.enable()
    for i = 1, 90 do emu.frameadvance() end
    timeline.go(0, 60)
    console.log(emu.framecount())
    for i = 1, 60 do emu.frameadvance() end
    local take, frame = timeline.now()
    console.log(take .. ":" .. frame .. " of " .. timeline.takes())
  )");
  rig.run_script(lua, 200);
  REQUIRE(rig.log.size() == 2);
  CHECK(rig.log[0] == "60");
  CHECK(rig.log[1] == "1:120 of 2");
}

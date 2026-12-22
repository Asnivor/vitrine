// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "common/hash.h"
#include "cores/registry.h"
#include "host/runner.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <string>

using namespace vitrine;

namespace {

const emu::CoreFactory& testcore() { return *cores::find_core("testcore"); }

emu::SettingsValues sync_values(std::initializer_list<const char*> assignments = {}) {
  emu::SettingsValues values(testcore().sync_schema());
  for (const char* a : assignments) {
    values.set_assignment(a);
  }
  return values;
}

host::Session make_session(const emu::SettingsValues& s) {
  return host::Session(testcore(), s, emu::SettingsValues(testcore().settings_schema()));
}

} // namespace

TEST_CASE("testcore is registered", "[testcore]") {
  REQUIRE(cores::find_core("testcore") != nullptr);
  CHECK(cores::find_core("nonexistent") == nullptr);
  CHECK(testcore().info().system == "Test Machine");
}

// The golden digest pins testcore's exact output. It must be identical on every compiler and OS;
// if this fails on one platform only, something platform-dependent has leaked into emulation.
// If testcore is changed on purpose, update the constant (vitrine-cli run --core testcore
// --frames 600 --input-seed 1 prints it).
TEST_CASE("testcore golden digest is identical on every platform", "[testcore][golden]") {
  auto s = make_session(sync_values());
  host::RunOptions options;
  options.frames = 600;
  options.input_seed = 1;
  options.record_frames = false;
  const auto record = host::run(s, options);
  CHECK(to_hex(record.run_digest) == "9d882ac14c863910");
}

TEST_CASE("testcore passes the determinism check across configurations", "[testcore][determinism]") {
  const char* config = GENERATE(as<const char*>{}, "resolution=320x240", "resolution=640x200", "refresh=59.94",
                                "poll_interval=3", "click_interval=7", "ram_kb=2048");
  INFO(config);
  const auto report = host::verify_determinism(testcore(), sync_values({config}), 300, 3);
  INFO(report.check << " at frame " << report.frame << ": " << report.detail);
  CHECK(report.passed);
}

TEST_CASE("the determinism check catches a wall-clock leak", "[testcore][determinism]") {
  const auto report = host::verify_determinism(testcore(), sync_values({"leak_wall_clock=true"}), 200, 1);
  CHECK_FALSE(report.passed);
  CHECK_FALSE(report.check.empty());
}

TEST_CASE("testcore produces exactly the audio its refresh rate implies", "[testcore][audio]") {
  SECTION("50 Hz: 960 samples every frame") {
    auto s = make_session(sync_values());
    auto in = s.make_input();
    for (int i = 0; i < 10; ++i) {
      s.run_frame(in);
      CHECK(s.core().audio().frames() == 960);
    }
  }
  SECTION("59.94 Hz: 1000 frames hold exactly 800800 samples (800.8 each), no drift") {
    auto s = make_session(sync_values({"refresh=59.94"}));
    auto in = s.make_input();
    std::size_t total = 0;
    for (int i = 0; i < 1000; ++i) {
      s.run_frame(in);
      const auto n = s.core().audio().frames();
      CHECK((n == 800 || n == 801));
      total += n;
    }
    CHECK(total == 800'800);
  }
}

TEST_CASE("testcore lag frames follow the poll interval", "[testcore]") {
  auto s = make_session(sync_values({"poll_interval=4"}));
  auto in = s.make_input();
  int lagged = 0;
  for (int i = 0; i < 40; ++i) {
    if (s.run_frame(in).lagged) {
      ++lagged;
    }
  }
  CHECK(lagged == 30);
  CHECK(s.core().counters().lag_count == 30);
}

TEST_CASE("testcore reports its virtual display size", "[testcore][video]") {
  auto s = make_session(sync_values({"resolution=640x200"}));
  auto in = s.make_input();
  s.run_frame(in);
  const auto v = s.core().video();
  CHECK(v.width == 640);
  CHECK(v.height == 200);
  CHECK(v.virtual_width == 640);
  CHECK(v.virtual_height == 480);
}

TEST_CASE("testcore output does not depend on whether video and audio were rendered", "[testcore]") {
  auto rendered = make_session(sync_values());
  auto skipped = make_session(sync_values());
  auto in = rendered.make_input();
  for (int i = 0; i < 30; ++i) {
    rendered.run_frame(in);
    skipped.run_frame(in, {.render_video = (i % 3 == 0), .render_audio = (i % 2 == 0)});
  }
  rendered.run_frame(in);
  skipped.run_frame(in);
  CHECK(rendered.digest() == skipped.digest());
  CHECK(rendered.save_state() == skipped.save_state());
}

TEST_CASE("testcore exposes memory domains and registers", "[testcore][services]") {
  auto s = make_session(sync_values({"ram_kb=4"}));
  auto* mem = s.core().service<emu::MemoryDomains>();
  REQUIRE(mem != nullptr);
  REQUIRE(mem->find("RAM") != nullptr);
  REQUIRE(mem->find("System Bus") != nullptr);
  CHECK(mem->main_memory()->size() == 4096);
  mem->find("RAM")->poke(100, 0x5A);
  CHECK(mem->find("System Bus")->peek(100) == 0x5A);

  auto* dbg = s.core().service<emu::Debuggable>();
  REQUIRE(dbg != nullptr);
  CHECK(dbg->set_register("BALL_X", 10));
  CHECK_FALSE(dbg->set_register("NOPE", 1));
  bool found = false;
  for (const auto& r : dbg->registers()) {
    if (r.name == "BALL_X") {
      found = true;
      CHECK(r.value == 10);
    }
  }
  CHECK(found);
}

TEST_CASE("testcore state is complete: a reloaded session continues identically", "[testcore]") {
  auto a = make_session(sync_values());
  auto in = a.make_input();
  for (int i = 0; i < 77; ++i) {
    in.set_pressed(0, i % 5 == 0);
    a.run_frame(in);
  }
  auto b = make_session(sync_values());
  b.load_state(a.save_state());
  for (int i = 0; i < 50; ++i) {
    in.set_pressed(1, i % 3 == 0);
    a.run_frame(in);
    b.run_frame(in);
    REQUIRE(a.digest() == b.digest());
  }
}

TEST_CASE("Looking ahead shows the picture to come and changes nothing", "[testcore][look_ahead]") {
  auto s = make_session(sync_values());
  host::RunOptions options;
  options.frames = 600;
  options.input_seed = 1;
  options.record_frames = false;
  options.look_ahead = 2;
  CHECK(to_hex(host::run(s, options).run_digest) == "9d882ac14c863910");

  auto input = s.make_input();
  s.run_frame(input);
  const auto now = s.digest().video;
  const auto* ahead = s.look_ahead(input, 2);
  REQUIRE(ahead != nullptr);
  const auto shown = host::hash_video(*ahead);
  CHECK(shown != now);
  s.run_frame(input);
  s.run_frame(input);
  CHECK(shown == s.digest().video);
  CHECK(s.look_ahead(input, 0) == nullptr);
}

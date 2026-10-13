// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/registry.h"
#include "host/input_generator.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

using namespace vitrine;
using Catch::Matchers::ContainsSubstring;

namespace {

const emu::CoreFactory& testcore() { return *cores::find_core("testcore"); }

host::Session make_session(std::initializer_list<const char*> sync = {}) {
  emu::SettingsValues values(testcore().sync_schema());
  for (const char* a : sync) {
    values.set_assignment(a);
  }
  return host::Session(testcore(), values, emu::SettingsValues(testcore().settings_schema()));
}

void run(host::Session& s, int frames) {
  const host::RandomInput gen(s.controller(), 7);
  auto in = s.make_input();
  for (int i = 0; i < frames; ++i) {
    gen.fill(in, s.core().counters().frame);
    s.run_frame(in);
  }
}

} // namespace

TEST_CASE("Session state round trip restores the exact machine", "[host][session]") {
  auto s = make_session();
  run(s, 50);
  const auto state = s.save_state();
  const auto digest_at_save = s.digest();
  run(s, 50);
  REQUIRE(s.core().counters().frame == 100);

  s.load_state(state);
  CHECK(s.core().counters().frame == 50);
  CHECK(s.save_state() == state);
  CHECK(s.digest().lagged == digest_at_save.lagged);
}

TEST_CASE("Session refuses states from different sync settings", "[host][session]") {
  auto a = make_session({"seed=5"});
  auto b = make_session({"seed=6"});
  run(a, 10);
  run(b, 3);
  const auto before = b.save_state();
  CHECK_THROWS_WITH(b.load_state(a.save_state()), ContainsSubstring("different sync settings"));
  CHECK(b.save_state() == before);
}

TEST_CASE("Session restores the core after a failed load", "[host][session]") {
  auto s = make_session();
  run(s, 20);
  auto corrupt = s.save_state();
  corrupt.resize(corrupt.size() - 10);  // truncated mid-RAM
  run(s, 5);
  const auto before = s.save_state();

  CHECK_THROWS_AS(s.load_state(corrupt), emu::StateError);
  CHECK(s.save_state() == before);
  CHECK(s.core().counters().frame == 25);
}

TEST_CASE("Session refuses a state saved with different media inserted", "[host][session]") {
  auto s = make_session();
  auto* bay = s.core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  bay->insert(0, {1, 2, 3}, "a.tap");
  run(s, 10);
  const auto state = s.save_state();

  bay->remove(0, 0);
  bay->insert(0, {4, 5, 6}, "b.tap");
  CHECK_THROWS_WITH(s.load_state(state), ContainsSubstring("different media"));

  bay->remove(0, 0);
  bay->insert(0, {1, 2, 3}, "a-again.tap");  // same bytes, different name: fine
  CHECK_NOTHROW(s.load_state(state));

  // A state from before a medium was added: the later entry goes, as the timeline moves back.
  bay->add(0, {7, 8, 9}, "c.tap");
  REQUIRE(bay->queue(0).size() == 2);
  CHECK_NOTHROW(s.load_state(state));
  CHECK(bay->queue(0).size() == 1);

  // A state needing media the queue doesn't have is refused.
  bay->add(0, {7, 8, 9}, "c.tap");
  run(s, 1);
  const auto two = s.save_state();
  bay->remove(0, 1);
  CHECK_THROWS_WITH(s.load_state(two), ContainsSubstring("saved with 2 media in the queue"));
}

TEST_CASE("Cosmetic settings change video but not machine state", "[host][session]") {
  auto s = make_session();
  run(s, 30);
  const auto state = s.save_state();
  auto in = s.make_input();
  s.run_frame(in);
  const auto plain = s.digest();

  s.load_state(state);
  emu::SettingsValues inverted(testcore().settings_schema());
  inverted.set_assignment("invert_colours=true");
  s.put_settings(inverted);
  s.run_frame(in);
  const auto inv = s.digest();

  CHECK(inv.video != plain.video);
  CHECK(inv.audio == plain.audio);
  s.load_state(state);  // the state carries no cosmetic settings, so it still loads
}

TEST_CASE("Session rejects settings built from another schema", "[host][session]") {
  const emu::SettingsSchema other;
  CHECK_THROWS_AS(host::Session(testcore(), emu::SettingsValues(other),
                                emu::SettingsValues(testcore().settings_schema())),
                  std::invalid_argument);
}

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/registry.h"
#include "host/input/binding.h"
#include "host/input/input_chain.h"

#include <catch2/catch_test_macros.hpp>

using namespace vitrine;
using host::Binding;
using host::HostInput;

namespace {

HostInput held(std::initializer_list<const char*> names) {
  HostInput in;
  for (const char* n : names) {
    in.pressed.insert(n);
  }
  return in;
}

} // namespace

TEST_CASE("Binding parses alternatives and chords", "[host][input]") {
  const auto b = Binding::parse("  Z ,Pad1 A,  Shift + X ");
  CHECK(b.to_string() == "Z, Pad1 A, Shift+X");
  CHECK(b.active(held({"Z"})));
  CHECK(b.active(held({"Pad1 A"})));
  CHECK(b.active(held({"Shift", "X"})));
  CHECK_FALSE(b.active(held({"X"})));       // a chord needs every part
  CHECK_FALSE(b.active(held({"Shift"})));
  CHECK_FALSE(b.active(held({})));
}

TEST_CASE("Binding tolerates empty parts and round-trips", "[host][input]") {
  CHECK(Binding::parse("").empty());
  CHECK(Binding::parse(" +").empty());
  const auto b = Binding::parse("A,,B");
  CHECK(b.to_string() == "A, B");
  CHECK(Binding::parse(b.to_string()) == b);
  CHECK(Binding::parse("Ctrl+Backspace").names() == std::vector<std::string>{"Ctrl", "Backspace"});
}

TEST_CASE("Binding to the comma key (SDL names it \",\")", "[host][input]") {
  const auto comma = Binding::parse(",");
  CHECK(comma.names() == std::vector<std::string>{","});
  CHECK(comma.active(held({","})));
  CHECK(Binding::parse(comma.to_string()) == comma);
  const auto alt = Binding::parse("Pad1 A, ,");
  CHECK(alt.names() == std::vector<std::string>{"Pad1 A", ","});
  CHECK(Binding::parse(alt.to_string()) == alt);
  CHECK(Binding::parse("Left Shift+,").names() == std::vector<std::string>{"Left Shift", ","});
  CHECK(Binding::parse(",, .").names() == std::vector<std::string>{",", "."});
}

TEST_CASE("InputChain maps host input onto the core's controls", "[host][input]") {
  const auto& factory = *cores::find_core("testcore");
  emu::ControllerDefinition def("Test");
  const auto up = def.add_button("P1 Up");
  const auto fire = def.add_button("P1 Fire");
  def.add_axis("P1 Paddle", {0, 255, 128});

  host::InputChain chain(def);
  chain.set_bindings({{"P1 Up", "Up, Pad1 Up"}, {"P1 Fire", "Z"}, {"No Such Control", "Q"}});
  CHECK(chain.bindings() == std::map<std::string, std::string>{{"P1 Fire", "Z"}, {"P1 Up", "Up, Pad1 Up"}});

  const auto& a = chain.latch(held({"Pad1 Up"}));
  CHECK(a.pressed(up));
  CHECK_FALSE(a.pressed(fire));
  CHECK(a.axis(0) == 128);

  const auto& b = chain.latch(held({"Z"}));
  CHECK_FALSE(b.pressed(up));
  CHECK(b.pressed(fire));
  (void)factory;
}

TEST_CASE("InputChain overrides last exactly one frame", "[host][input]") {
  emu::ControllerDefinition def("Test");
  const auto up = def.add_button("P1 Up");
  const auto fire = def.add_button("P1 Fire");
  def.add_axis("P1 Paddle", {0, 255, 128});
  host::InputChain chain(def);
  chain.set_bindings({{"P1 Up", "Up"}});

  chain.override_button(fire, true);
  chain.override_button(up, false);  // an override beats the physical binding
  chain.override_axis(0, 7);
  const auto& first = chain.latch(held({"Up"}));
  CHECK(first.pressed(fire));
  CHECK_FALSE(first.pressed(up));
  CHECK(first.axis(0) == 7);

  const auto& second = chain.latch(held({"Up"}));
  CHECK_FALSE(second.pressed(fire));
  CHECK(second.pressed(up));
  CHECK(second.axis(0) == 128);

  chain.override_button(fire, true);
  CHECK(chain.latch_overrides_only().pressed(fire));
  CHECK_FALSE(chain.latch_overrides_only().pressed(fire));
}

TEST_CASE("testcore's default bindings all name real controls", "[host][input]") {
  const auto& factory = *cores::find_core("testcore");
  const emu::SettingsValues sync(factory.sync_schema());
  const emu::SettingsValues settings(factory.settings_schema());
  const auto core = factory.create({sync, settings, true, {}, {}});
  for (const auto& [control, binding] : factory.default_bindings()) {
    INFO(control);
    CHECK(core->controller().find_button(control).has_value());
    CHECK_FALSE(Binding::parse(binding).empty());
  }
}

TEST_CASE("Binding reports the most specific chord that matched", "[host][input]") {
  const auto b = Binding::parse("F6, Shift+F6");
  CHECK(b.matched(held({})) == nullptr);
  REQUIRE(b.matched(held({"F6"})) != nullptr);
  CHECK(b.matched(held({"F6"}))->size() == 1);
  CHECK(b.matched(held({"Shift", "F6"}))->size() == 2);
}

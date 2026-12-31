// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/registry.h"
#include "host/input/binding.h"
#include "host/input/default_bindings.h"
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

TEST_CASE("Bindings: a key and a gamepad button for the same control, each changed alone", "[input]") {
  using Device = Binding::Device;
  const auto fire = Binding::parse("Pad1 A, Keypad 0, Shift+X");
  CHECK(fire.on(Device::Gamepad).to_string() == "Pad1 A");
  CHECK(fire.on(Device::Keys).to_string() == "Keypad 0, Shift+X");
  const auto changed = fire.replaced(Device::Keys, Binding::parse("Space"));
  CHECK(changed.to_string() == "Pad1 A, Space");
  CHECK(changed.replaced(Device::Gamepad, Binding::parse("Pad2 B")).to_string() == "Pad2 B, Space");
  CHECK(changed.replaced(Device::Gamepad, {}).to_string() == "Space");
  CHECK(Binding().replaced(Device::Gamepad, Binding::parse("Pad1 A")).to_string() == "Pad1 A");
  CHECK(fire.replaced(Device::Keys, fire.on(Device::Keys)) == fire);
  // an analogue control's
  const auto stick = Binding::parse("-Pad1 LStickX, Left to Right");
  CHECK(stick.on(Device::Gamepad).to_string() == "-Pad1 LStickX");
  CHECK(stick.replaced(Device::Keys, Binding::parse("A to D")).to_string() == "-Pad1 LStickX, A to D");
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
  // the keypad's plus and comma, and other spellings of SDL's names
  CHECK(Binding::parse("Keypad +").names() == std::vector<std::string>{"Keypad Plus"});
  CHECK(Binding::parse("Keypad ,, A").names() == std::vector<std::string>{"Keypad Comma", "A"});
  CHECK(Binding::parse("Left Control+Keypad +, Page Up").names() ==
        std::vector<std::string>{"Left Ctrl", "Keypad Plus", "PageUp"});
  CHECK(Binding::parse("Backslash").to_string() == "\\");
}

TEST_CASE("InputChain: a chord's key is the chord's alone", "[host][input]") {
  emu::ControllerDefinition def("Test");
  const auto one = def.add_button("Key 1");
  const auto alt = def.add_button("Key Alt");
  const auto f1 = def.add_button("Key F1");
  const auto fire = def.add_button("P1 Fire");
  const auto pause = def.add_button("P1 Pause");
  host::InputChain chain(def);
  chain.set_bindings({{"Key 1", "1"},
                      {"Key Alt", "Left Alt"},
                      {"Key F1", "Left Alt+1, F1"},
                      {"P1 Fire", "Pad1 A"},
                      {"P1 Pause", "Pad1 A+Pad1 B"}});
  const auto& chord = chain.latch(held({"Left Alt", "1"}));
  CHECK(chord.pressed(f1));
  CHECK_FALSE(chord.pressed(one));
  CHECK(chord.pressed(alt)); // it went down before
  CHECK(chain.latch(held({"1"})).pressed(one));
  const auto& pads = chain.latch(held({"Pad1 A", "Pad1 B"})); // a gamepad's buttons are shared
  CHECK(pads.pressed(fire));
  CHECK(pads.pressed(pause));
}

TEST_CASE("InputChain maps host input onto the core's controls", "[host][input]") {
  const auto& factory = *cores::find_core("testcore");
  emu::ControllerDefinition def("Test");
  const auto up = def.add_button("P1 Up");
  const auto fire = def.add_button("P1 Fire");
  def.add_axis("P1 Paddle", {0, 255, 128});

  host::InputChain chain(def);
  chain.set_bindings({{"P1 Up", "Up, Pad1 Up"}, {"P1 Fire", "Z"}, {"No Such Control", "Q"}});
  CHECK(chain.bindings() ==
        std::map<std::string, std::string>{{"P1 Fire", "Z"}, {"P1 Paddle", ""}, {"P1 Up", "Up, Pad1 Up"}});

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

// The joystick ports swapped: what the bindings give port 1 goes to port 2 and back; a script's override still names
// the port the machine sees; with no "P1"/"P2" pairs there is nothing to swap.
TEST_CASE("InputChain swaps the joystick ports", "[host][input]") {
  emu::ControllerDefinition def("test");
  const auto p1_up = def.add_button("P1 Up");
  const auto p1_fire = def.add_button("P1 Button");
  const auto p2_up = def.add_button("P2 Up");
  const auto p2_fire = def.add_button("P2 Button");
  const auto key = def.add_button("Key A");
  host::InputChain chain(def);
  chain.set_bindings({{"P2 Up", "Up"}, {"P2 Button", "Space"}, {"P1 Up", "W"}, {"Key A", "A"}});
  REQUIRE(chain.can_swap_ports());

  auto f = chain.latch(held({"Up", "Space", "A"}));
  CHECK(f.pressed(p2_up));
  CHECK(f.pressed(p2_fire));
  CHECK_FALSE(f.pressed(p1_up));

  chain.set_ports_swapped(true);
  CHECK(chain.ports_swapped());
  f = chain.latch(held({"Up", "Space", "A"}));
  CHECK(f.pressed(p1_up));
  CHECK(f.pressed(p1_fire));
  CHECK_FALSE(f.pressed(p2_up));
  CHECK_FALSE(f.pressed(p2_fire));
  CHECK(f.pressed(key));  // not a port's
  f = chain.latch(held({"W"}));
  CHECK(f.pressed(p2_up));  // and back
  CHECK_FALSE(f.pressed(p1_up));

  chain.override_button(p2_fire, true);  // a script names the port as the machine sees it
  f = chain.latch(held({}));
  CHECK(f.pressed(p2_fire));
  CHECK_FALSE(f.pressed(p1_fire));

  emu::ControllerDefinition single("one");
  single.add_button("P1 Up");
  host::InputChain one(single);
  CHECK_FALSE(one.can_swap_ports());
  one.set_ports_swapped(true);
  CHECK_FALSE(one.ports_swapped());
}

TEST_CASE("InputChain moves an analogue control with a stick", "[host][input]") {
  emu::ControllerDefinition controls("test");
  const auto x = controls.add_axis("P1 X", {0, 255, 128}, "Joystick");
  const auto y = controls.add_axis("P2 X", {-127, 127, 0}, "Joystick");
  host::InputChain chain(controls);
  chain.set_bindings({{"P1 X", "Pad1 LStickX,Pad1 DPadX"}, {"P2 X", "-Pad2 LStickX"}});
  CHECK(chain.bindings().at("P1 X") == "Pad1 LStickX, Pad1 DPadX");
  CHECK(chain.bindings().at("P2 X") == "-Pad2 LStickX");

  host::HostInput host;
  host.axes = {{"Pad1 LStickX", 0.05f}, {"Pad2 LStickX", 1.0f}}; // at rest, and all the way right
  CHECK_FALSE(chain.axis_pushed(x, host));
  CHECK(chain.latch(host).axis(x) == 128);
  CHECK(chain.current().axis(y) == -127);

  host.axes = {{"Pad1 LStickX", -0.52f}}; // halfway between the play in the middle and the end
  CHECK(chain.latch(host).axis(x) == 64);
  host.axes = {{"Pad1 LStickX", -0.52f}, {"Pad1 DPadX", 1.0f}};
  CHECK(chain.latch(host).axis(x) == 255);

  chain.set_ports_swapped(true);
  if (chain.can_swap_ports()) {
    CHECK(chain.latch(host).axis(y) == 255);
  }
  chain.override_axis(x, 3); // a script's or the pointer's is what counts
  CHECK(chain.latch(host).axis(x) == 3);
}

TEST_CASE("InputChain moves an analogue control with two keys", "[host][input]") {
  emu::ControllerDefinition controls("test");
  const auto x = controls.add_axis("P1 X", {0, 255, 128}, "Joystick");
  host::InputChain chain(controls);
  chain.set_bindings({{"P1 X", "Pad1 LStickX, Keypad 4 to Keypad 6"}});
  CHECK(chain.bindings().at("P1 X") == "Pad1 LStickX, Keypad 4 to Keypad 6");
  CHECK(chain.bound_names().contains("Keypad 6"));

  CHECK(chain.latch(held({})).axis(x) == 128);
  CHECK(chain.latch(held({"Keypad 4"})).axis(x) == 0);
  CHECK(chain.latch(held({"Keypad 6"})).axis(x) == 255);
  CHECK(chain.latch(held({"Keypad 4", "Keypad 6"})).axis(x) == 128);
}

TEST_CASE("InputChain's keyboard joystick takes its keys from the machine", "[host][input]") {
  emu::ControllerDefinition controls("test");
  const auto cursor = controls.add_button("Key Left", "Keyboard");
  const auto control = controls.add_button("Key Ctrl", "Keyboard");
  const auto left = controls.add_button("P1 Left", "Joystick");
  controls.add_button("P1 Right", "Joystick");
  const auto fire = controls.add_button("P1 Fire", "Joystick");
  const auto bindings =
      host::default_bindings({{"Key Left", "Left, Keypad 4"}, {"Key Ctrl", "Left Ctrl, Right Ctrl"}}, controls);
  host::InputChain chain(controls);
  chain.set_bindings(bindings);
  const auto keys = held({"Left", "Right Ctrl"});
  CHECK(chain.latch(keys).pressed(cursor));
  CHECK_FALSE(chain.current().pressed(left));

  chain.set_keyboard_joystick(host::keyboard_joystick(bindings, controls));
  CHECK(chain.keyboard_joystick());
  CHECK(chain.latch(keys).pressed(left));
  CHECK(chain.current().pressed(fire));
  CHECK_FALSE(chain.current().pressed(cursor));
  CHECK_FALSE(chain.current().pressed(control));
  CHECK(chain.latch(held({"Left Ctrl"})).pressed(control));

  chain.set_keyboard_joystick({});
  CHECK_FALSE(chain.keyboard_joystick());
  CHECK(chain.latch(keys).pressed(cursor));
}

TEST_CASE("Which gamepads play a player, for vibration", "[host][input]") {
  emu::ControllerDefinition def("Test");
  def.add_button("P1 A", "Pad");
  def.add_button("P2 A", "Pad");
  def.add_axis("P2 Stick", {0, 255, 128}, "Pad");
  def.add_button("Reset", "Console");
  host::InputChain chain(def);
  chain.set_bindings({{"P1 A", "Z, Pad1 A"}, {"P2 A", "Pad2 A"}, {"P2 Stick", "Pad3 LStickX"}, {"Reset", "Pad4 Back"}});
  CHECK(chain.pads_of(0) == std::set<int>{1, 4});
  CHECK(chain.pads_of(1) == std::set<int>{2, 3});
  CHECK(chain.pads_of(2).empty());
  chain.set_ports_swapped(true);
  CHECK(chain.pads_of(1) == std::set<int>{1, 4});
}

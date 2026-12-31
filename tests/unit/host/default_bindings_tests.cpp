// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/registry.h"
#include "emu/controller.h"
#include "host/firmware/firmware_manager.h"
#include "host/input/analogue.h"
#include "host/input/default_bindings.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <memory>
#include <string>

using namespace vitrine;
using host::Bindings;

namespace {

void add_joystick(emu::ControllerDefinition& controls, const std::string& player,
                  std::initializer_list<const char*> fires) {
  for (const char* direction : {"Up", "Down", "Left", "Right"}) {
    controls.add_button(player + " " + direction, "Joystick");
  }
  for (const char* fire : fires) {
    controls.add_button(player + " " + fire, "Joystick");
  }
}

} // namespace

TEST_CASE("Default bindings: joysticks that the core leaves unbound get the gamepads in turn", "[host][binds]") {
  emu::ControllerDefinition controls("Test");
  add_joystick(controls, "P1", {"Fire 1", "Fire 2"});
  add_joystick(controls, "P2", {"Fire"});
  controls.add_button("Key A", "Keyboard");
  const auto bindings = host::default_bindings({{"Key A", "A"}}, controls);
  CHECK(bindings.at("P1 Up") == "Pad1 Up, Pad1 LStickUp, Keypad 8");
  CHECK(bindings.at("P1 Fire 1") == "Pad1 A, Keypad 0");
  CHECK(bindings.at("P1 Fire 2") == "Pad1 B, Keypad .");
  CHECK(bindings.at("P2 Fire") == "Pad2 A");
  CHECK(bindings.at("Key A") == "A");
}

TEST_CASE("Default bindings: a gamepad that the core uses is not given twice", "[host][binds]") {
  emu::ControllerDefinition controls("Test");
  add_joystick(controls, "P1", {"Fire"});
  add_joystick(controls, "P2", {"Fire"});
  const auto bindings = host::default_bindings({{"P2 Fire", "Pad1 A"}}, controls);
  CHECK(bindings.at("P1 Fire") == "Pad2 A");
  CHECK(bindings.at("P2 Fire") == "Pad1 A");
  CHECK_FALSE(bindings.contains("P2 Up")); // the core's own choice
}

TEST_CASE("Default bindings: the first mouse's buttons are the host's", "[host][binds]") {
  emu::ControllerDefinition controls("Test");
  for (const char* button : {"P1 Mouse Left", "P1 Mouse Right", "P2 Mouse Left"}) {
    controls.add_button(button, "Mouse");
  }
  const auto bindings = host::default_bindings({}, controls);
  CHECK(bindings.at("P1 Mouse Left") == "Mouse Left");
  CHECK(bindings.at("P1 Mouse Right") == "Mouse Right");
  CHECK_FALSE(bindings.contains("P2 Mouse Left"));
}

TEST_CASE("Changed bindings: only what differs from the defaults", "[host][binds]") {
  const Bindings defaults{{"P1 Up", "Pad1 Up, Pad1 LStickUp"}, {"Key A", "A"}, {"Key B", "B"}};
  const Bindings now{{"P1 Up", "Pad1 Up,Pad1 LStickUp"}, {"Key A", "Q"}, {"Key B", ""}, {"Power", ""}};
  CHECK(host::changed_bindings(now, defaults) == Bindings{{"Key A", "Q"}, {"Key B", ""}});
}

TEST_CASE("Default bindings: every machine's joystick and mouse can be used at once", "[host][binds]") {
  // the worktrees' tests and CI have no local firmware: the cores that need it are tried where it is
  const std::filesystem::path source = VITRINE_SOURCE_DIR;
  host::FirmwareManager firmware(source / "tests/data/local/firmware", source / "firmware");
  for (const auto* factory : cores::all_cores()) {
    std::unique_ptr<host::Session> session;
    host::SessionOptions options;
    options.firmware = firmware.provider(factory->firmware());
    try {
      session = std::make_unique<host::Session>(*factory, emu::SettingsValues(factory->sync_schema()),
                                                emu::SettingsValues(factory->settings_schema()), options);
    } catch (const std::exception&) {
      continue; // its firmware isn't here
    }
    INFO(factory->info().id);
    const auto bindings = host::default_bindings(factory->default_bindings(), session->controller());
    bool stick = false;
    bool stick_bound = false;
    for (const auto& button : session->controller().buttons()) {
      const auto at = bindings.find(button.name);
      const bool bound = at != bindings.end() && !at->second.empty();
      if (button.name.ends_with("Mouse Left")) {
        CHECK((bound || !button.name.starts_with("P1 ")));
      }
      if (emu::player_number(button.name) > 0 && button.name.ends_with(" Left") &&
          !button.name.ends_with("Mouse Left")) {
        stick = true;
        stick_bound |= bound && at->second.find("Pad") != std::string::npos;
      }
    }
    CHECK(stick == stick_bound);
  }
}

TEST_CASE("Default bindings: analogue joysticks and paddles get the gamepad's sticks", "[host][binds]") {
  SECTION("a joystick with keys for its ends keeps the pad's cross for them") {
    emu::ControllerDefinition controls("test");
    for (const char* name : {"P1 Up", "P1 Down", "P1 Left", "P1 Right", "P1 Fire"}) {
      controls.add_button(name, "Joystick");
    }
    controls.add_axis("P1 X", {-127, 127, 0}, "Joystick");
    controls.add_axis("P1 Y", {-127, 127, 0}, "Joystick");
    const auto bindings = host::default_bindings({}, controls);
    CHECK(bindings.at("P1 X") == "Pad1 LStickX");
    CHECK(bindings.at("P1 Y") == "Pad1 LStickY");
    CHECK(bindings.at("P1 Left") == "Pad1 Left, Keypad 4");
    CHECK(bindings.at("P1 Up") == "Pad1 Up, Keypad 8");
    CHECK(host::pointer_axes(controls).empty());
  }
  SECTION("a joystick without keys gets the cross as well, and the pointer moves the first") {
    emu::ControllerDefinition controls("test");
    for (const char* name : {"P1 X", "P1 Y", "P2 X", "P2 Y"}) {
      controls.add_axis(name, {0, 255, 128}, "Joystick");
    }
    const auto bindings = host::default_bindings({}, controls);
    CHECK(bindings.at("P1 X") == "Pad1 LStickX, Pad1 DPadX, Keypad 4 to Keypad 6");
    CHECK(bindings.at("P2 Y") == "Pad2 LStickY, Pad2 DPadY");
    CHECK(host::pointer_axes(controls).size() == 2);
  }
  SECTION("paddles numbered through are two to a joystick") {
    emu::ControllerDefinition controls("test");
    for (const char* name : {"P1 Left", "P1 Right", "P2 Left", "P2 Right"}) {
      controls.add_button(name, "Game port");
    }
    for (int paddle = 0; paddle < 4; ++paddle) {
      controls.add_axis("Paddle " + std::to_string(paddle), {0, 255, 127}, "Game port");
    }
    const auto bindings = host::default_bindings({{"P1 Left", "Left, Pad1 Left, Pad1 LStickLeft"}}, controls);
    CHECK(bindings.at("P1 Left") == "Left, Pad1 Left");
    CHECK(bindings.at("Paddle 1") == "Pad1 LStickY");
    CHECK(bindings.at("Paddle 2") == "Pad2 LStickX");
  }
  SECTION("a pair of paddles in the second port is the first gamepad's") {
    emu::ControllerDefinition controls("test");
    controls.add_button("P2 Paddle A Button", "Paddles 2");
    controls.add_axis("P2 Paddle A", {0, 228, 114}, "Paddles 2");
    controls.add_axis("P2 Paddle B", {0, 228, 114}, "Paddles 2");
    const auto bindings = host::default_bindings({{"P2 Paddle A Button", "Mouse Left"}}, controls);
    CHECK(bindings.at("P2 Paddle A") == "Pad1 LStickX");
    CHECK(bindings.at("P2 Paddle B") == "Pad1 RStickX");
    CHECK(bindings.at("P2 Paddle A Button") == "Mouse Left, Pad1 A");
    CHECK(host::pointer_axes(controls).size() == 2);
  }
  SECTION("a knob with keys that turn it is left to them") {
    emu::ControllerDefinition controls("test");
    controls.add_button("P1 Knob Left", "Hand control 1");
    controls.add_button("P1 Knob Right", "Hand control 1");
    controls.add_axis("P1 Knob", {0, 255, 128}, "Hand control 1");
    CHECK_FALSE(host::default_bindings({}, controls).contains("P1 Knob"));
  }
}

TEST_CASE("Default bindings: a key's second host key gives way to the key whose first it is", "[host][binds]") {
  const Bindings core = {{"Key Insert", "Insert, Keypad +"}, {"Key Pad +", "Keypad +"}, {"Key Return", "Return, ="}};
  emu::ControllerDefinition full("Test");
  emu::ControllerDefinition small("Test");
  for (const char* name : {"Key Insert", "Key Return"}) {
    full.add_button(name, "Keyboard");
    small.add_button(name, "Keyboard");
  }
  full.add_button("Key Pad +", "Keyboard");
  CHECK(host::default_bindings(core, full).at("Key Insert") == "Insert");
  CHECK(host::default_bindings(core, small).at("Key Insert") == "Insert, Keypad +");
  CHECK(host::default_bindings(core, full).at("Key Return") == "Return, =");
}

TEST_CASE("Default bindings: of two keys with one host key, the one that has another gives it up", "[host][binds]") {
  const Bindings core = {{"Key Colon", "', Right Alt+;"}, {"Key Quote", "'"}, {"Pad 1", "1, Keypad 1"}, {"Key 1", "1"}};
  emu::ControllerDefinition both("Test");
  emu::ControllerDefinition pad("Test");
  for (const char* name : {"Key Colon", "Pad 1"}) {
    both.add_button(name, "Keyboard");
    pad.add_button(name, "Keyboard");
  }
  both.add_button("Key Quote", "Keyboard");
  both.add_button("Key 1", "Keyboard");
  CHECK(host::default_bindings(core, both).at("Key Colon") == "Right Alt+;");
  CHECK(host::default_bindings(core, both).at("Pad 1") == "Keypad 1");
  CHECK(host::default_bindings(core, pad).at("Key Colon") == "', Right Alt+;");
  CHECK(host::default_bindings(core, pad).at("Pad 1") == "1, Keypad 1");
}

TEST_CASE("Default bindings: the first joystick has keys as well as a gamepad", "[host][binds]") {
  emu::ControllerDefinition controls("test");
  for (const char* name : {"P1 Up", "P1 Down", "P1 Left", "P1 Right", "P1 Fire", "P1 Start", "P2 Left", "P2 Right"}) {
    controls.add_button(name, "Joystick");
  }
  controls.add_button("Key 4", "Keyboard");
  SECTION("the numeric keypad's") {
    const auto bindings = host::default_bindings({}, controls);
    CHECK(bindings.at("P1 Down") == "Pad1 Down, Pad1 LStickDown, Keypad 2");
    CHECK(bindings.at("P1 Fire") == "Pad1 A, Keypad 0");
    CHECK(bindings.at("P1 Start") == "Pad1 Start, Keypad Enter");
    CHECK(bindings.at("P2 Left").find("Keypad") == std::string::npos);
  }
  SECTION("the cursor keys where the machine has a keypad of its own") {
    const auto bindings = host::default_bindings({{"Key 4", "Keypad 4"}}, controls);
    CHECK(bindings.at("P1 Down") == "Pad1 Down, Pad1 LStickDown, Down");
    CHECK(bindings.at("P1 Fire") == "Pad1 A, Right Ctrl");
  }
  SECTION("none where the machine has both") {
    const auto bindings = host::default_bindings({{"Key 4", "Keypad 4, Left"}}, controls);
    CHECK(bindings.at("P1 Down") == "Pad1 Down, Pad1 LStickDown");
  }
  SECTION("the core's own keys stay as they are") {
    const auto bindings = host::default_bindings({{"P1 Left", "Q, Pad1 Left"}}, controls);
    CHECK(bindings.at("P1 Left") == "Q, Pad1 Left");
    CHECK_FALSE(bindings.contains("P1 Down"));
  }
}

TEST_CASE("Default bindings: a machine's F keys are on the PC's", "[host][binds]") {
  const auto bindings = host::with_function_keys({{"Key F1", "Keypad 1"},
                                                  {"Key PF2", "Left Alt+2"},
                                                  {"f0", ""},
                                                  {"Key F13", "Left Alt+3"},
                                                  {"Key F3", "F4"},
                                                  {"Key F4", "Home"},
                                                  {"Key F", "F"}});
  CHECK(bindings.at("Key F1") == "Keypad 1, F1");
  CHECK(bindings.at("Key PF2") == "Left Alt+2, F2");
  CHECK(bindings.at("f0") == "F10");
  CHECK(bindings.at("Key F13") == "Left Alt+3");
  CHECK(bindings.at("Key F3") == "F4, F3");
  CHECK(bindings.at("Key F4") == "Home"); // another key has it
  CHECK(bindings.at("Key F") == "F");
}

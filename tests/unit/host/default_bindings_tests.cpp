// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/registry.h"
#include "emu/controller.h"
#include "host/firmware/firmware_manager.h"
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
  CHECK(bindings.at("P1 Up") == "Pad1 Up, Pad1 LStickUp");
  CHECK(bindings.at("P1 Fire 1") == "Pad1 A");
  CHECK(bindings.at("P1 Fire 2") == "Pad1 B");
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

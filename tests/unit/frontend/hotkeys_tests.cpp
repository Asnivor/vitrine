// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "frontend/hotkeys.h"

#include "host/config.h"

#include <catch2/catch_test_macros.hpp>

#include <string>
#include <unordered_set>

using vitrine::frontend::Hotkey;
using vitrine::frontend::Hotkeys;
using vitrine::frontend::KeyPriority;
using vitrine::host::HostInput;

namespace {

const std::unordered_set<std::string> kMachine = {"F5", "Shift", "Return", "Pad1 LT"};

} // namespace

TEST_CASE("Only the hotkeys that were changed are saved", "[frontend][hotkeys]") {
  vitrine::host::Config config;
  Hotkeys keys;
  keys.save(config);
  CHECK(config.dump().find("hotkeys") == std::string::npos);
  const auto usual = keys.binding_text(Hotkey::SaveState);
  keys.set_binding(Hotkey::SaveState, "F9");
  keys.save(config);
  Hotkeys loaded;
  loaded.load(config);
  CHECK(loaded.binding_text(Hotkey::SaveState) == "F9");
  loaded.restore_default(Hotkey::SaveState);
  loaded.save(config);
  Hotkeys again;
  again.load(config);
  CHECK(again.binding_text(Hotkey::SaveState) == usual);
  CHECK(config.dump().find("F9") == std::string::npos);
}

TEST_CASE("A key that Vitrine and the machine share goes to the one chosen", "[frontend][hotkeys]") {
  Hotkeys keys;
  HostInput input{{"F5", "A"}, {}};

  SECTION("Vitrine first") {
    keys.update(input, kMachine, KeyPriority::Vitrine);
    CHECK(keys.pressed(Hotkey::SaveState));
    CHECK(keys.clash() == "F5");
    keys.strip_held(input);
    CHECK(input.pressed == std::unordered_set<std::string>{"A"});
  }
  SECTION("the machine first") {
    keys.update(input, kMachine, KeyPriority::Machine);
    CHECK_FALSE(keys.pressed(Hotkey::SaveState));
    CHECK(keys.clash() == "F5");
  }
  SECTION("both") {
    keys.update(input, kMachine, KeyPriority::Both);
    CHECK(keys.pressed(Hotkey::SaveState));
  }
  // the clash is told of once, not for as long as the key is held
  const HostInput held{{"F5"}, {}};
  keys.update(held, kMachine, KeyPriority::Machine);
  keys.update(held, kMachine, KeyPriority::Machine);
  CHECK(keys.clash().empty());
}

TEST_CASE("With the machine first, the hotkeys on other keys still work", "[frontend][hotkeys]") {
  Hotkeys keys;
  keys.update({{"F7"}, {}}, kMachine, KeyPriority::Machine);
  CHECK(keys.pressed(Hotkey::LoadState));
  CHECK(keys.clash().empty());
  // Shift is the machine's, F6 isn't
  keys.update({{"Shift", "F6"}, {}}, kMachine, KeyPriority::Machine);
  CHECK(keys.pressed(Hotkey::PreviousSlot));
  // the way back works even where the machine has that key
  keys.update({{"Shift", "ScrollLock"}, {}}, {"ScrollLock"}, KeyPriority::Machine);
  CHECK(keys.pressed(Hotkey::ToggleInputPriority));
}

TEST_CASE("A gamepad's buttons are the machine's, but for the menu's", "[frontend][hotkeys]") {
  Hotkeys keys;
  keys.update({{"Pad1 LT", "Pad1 Guide"}, {}}, {"Pad1 LT", "Pad1 Guide"}, KeyPriority::Vitrine);
  CHECK_FALSE(keys.held(Hotkey::Rewind));
  CHECK(keys.held(Hotkey::Menu));
  CHECK(keys.clash().empty());
}

TEST_CASE("A hotkey hides its own key from the machine, and not Shift", "[frontend][hotkeys]") {
  Hotkeys keys;
  HostInput input{{"Shift", "Left Shift", "F6"}, {}};
  keys.update(input, {}, KeyPriority::Vitrine);
  keys.strip_held(input);
  CHECK(input.pressed == std::unordered_set<std::string>{"Shift", "Left Shift"});
}

TEST_CASE("The choice of who gets a key goes round, and is kept as text", "[frontend][hotkeys]") {
  for (const auto p : {KeyPriority::Vitrine, KeyPriority::Machine, KeyPriority::Both}) {
    CHECK(vitrine::frontend::key_priority(to_string(p)) == p);
    CHECK(next(next(next(p))) == p);
  }
  CHECK(vitrine::frontend::key_priority("") == KeyPriority::Vitrine);
}

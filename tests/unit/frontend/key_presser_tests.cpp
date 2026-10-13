// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "frontend/key_presser.h"

#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

using vitrine::frontend::KeyPresser;
using Held = std::vector<std::string>;

TEST_CASE("A clicked key is held for a few frames, then released", "[frontend][keyboard]") {
  KeyPresser k;
  CHECK(k.idle());
  k.click("Key A", false);
  for (int i = 0; i < KeyPresser::kPressFrames; ++i) {
    CHECK(k.next_frame() == Held{"Key A"});
  }
  CHECK(k.next_frame().empty());
  CHECK(k.idle());
}

TEST_CASE("A shift latches until the next key has been pressed", "[frontend][keyboard]") {
  KeyPresser k;
  k.click("Key Caps Shift", true);
  CHECK(k.held("Key Caps Shift"));
  CHECK(k.next_frame() == Held{"Key Caps Shift"});
  CHECK(k.next_frame() == Held{"Key Caps Shift"});  // stays down while nothing else is pressed
  k.click("Key Symbol Shift", true);
  k.click("Key 0", false);
  for (int i = 0; i < KeyPresser::kPressFrames; ++i) {
    CHECK(k.next_frame() == Held{"Key Caps Shift", "Key Symbol Shift", "Key 0"});
  }
  CHECK(k.next_frame().empty());  // the shifts went with the key
}

TEST_CASE("Clicking a latched shift again releases it", "[frontend][keyboard]") {
  KeyPresser k;
  k.click("Key Symbol Shift", true);
  k.click("Key Symbol Shift", true);
  CHECK(k.idle());
  CHECK(k.next_frame().empty());
}

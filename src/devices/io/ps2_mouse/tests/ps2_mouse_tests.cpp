// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/ps2_mouse/ps2_mouse.h"

#include <catch2/catch_test_macros.hpp>

#include <vector>

namespace {

std::vector<int> bytes(vitrine::devices::Ps2Mouse& mouse) {
  std::vector<int> result;
  while (mouse.has_byte()) {
    result.push_back(mouse.take_byte());
  }
  return result;
}

} // namespace

TEST_CASE("PS/2 mouse: self-test, enable and reports", "[ps2mouse]") {
  vitrine::devices::Ps2Mouse mouse;
  CHECK_FALSE(mouse.has_byte());
  mouse.advance(400'000);
  CHECK(bytes(mouse) == std::vector<int>{0xAA, 0x00});

  mouse.move(5, -3);
  mouse.advance(20'000);
  CHECK_FALSE(mouse.has_byte()); // it says nothing until it is enabled

  mouse.receive(0xF4);
  CHECK(bytes(mouse) == std::vector<int>{0xFA});
  mouse.advance(20'000);
  CHECK(bytes(mouse) == std::vector<int>{0x28, 0x05, 0xFD});

  mouse.set_buttons(vitrine::devices::Ps2Mouse::kMiddle);
  mouse.advance(1'000);
  CHECK_FALSE(mouse.has_byte()); // a hundred reports a second
  mouse.advance(10'000);
  CHECK(bytes(mouse) == std::vector<int>{0x0C, 0x00, 0x00});
}

TEST_CASE("PS/2 mouse: identity, settings and an unknown command", "[ps2mouse]") {
  vitrine::devices::Ps2Mouse mouse;
  mouse.receive(0xF2);
  CHECK(bytes(mouse) == std::vector<int>{0xFA, 0x00});
  mouse.receive(0xF3);
  mouse.receive(40);
  mouse.receive(0xE8);
  mouse.receive(3);
  mouse.receive(0xE9);
  CHECK(bytes(mouse) == std::vector<int>{0xFA, 0x00, 0x03, 40});
  mouse.receive(0x12);
  CHECK(bytes(mouse) == std::vector<int>{0xFE});
}

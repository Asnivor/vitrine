// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/amx_cpc_mouse/amx_cpc_mouse.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>

namespace vitrine::devices {
namespace {

std::uint8_t look(AmxCpcMouse& mouse) {
  mouse.select(true);
  const auto pins = mouse.pins();
  mouse.select(false);
  return pins;
}

} // namespace

TEST_CASE("The CPC's AMX mouse gives a step each time the joystick is read", "[amx_cpc_mouse]") {
  AmxCpcMouse mouse;
  CHECK(look(mouse) == 0xFF);
  mouse.move(2, -1, false, false, false);
  CHECK(mouse.pins() == 0xFF); // not while the row isn't selected
  CHECK(look(mouse) == 0xF6);  // right and up
  CHECK(look(mouse) == 0xF7);
  CHECK(look(mouse) == 0xFF);
  mouse.move(-1, 1, false, false, false);
  CHECK(look(mouse) == 0xF9);
  CHECK(look(mouse) == 0xFF);
}

TEST_CASE("The CPC's AMX mouse has the joystick's three buttons", "[amx_cpc_mouse]") {
  AmxCpcMouse mouse;
  mouse.move(0, 0, true, false, false);
  CHECK(look(mouse) == 0xDF);
  mouse.move(0, 0, false, false, true);
  CHECK(look(mouse) == 0xEF);
  mouse.move(0, 0, false, true, false);
  CHECK(look(mouse) == 0xBF);
}

} // namespace vitrine::devices

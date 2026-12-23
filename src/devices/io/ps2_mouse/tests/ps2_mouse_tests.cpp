// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/ps2_mouse/ps2_mouse.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <vector>

namespace vitrine::devices {
namespace {

using Bytes = std::vector<std::uint8_t>;

Bytes take_all(Ps2Mouse& mouse) {
  Bytes result;
  while (mouse.has_byte()) {
    result.push_back(mouse.take_byte());
  }
  return result;
}

Bytes command(Ps2Mouse& mouse, std::uint8_t value) {
  mouse.receive(value);
  return take_all(mouse);
}

Ps2Mouse started() {
  Ps2Mouse mouse;
  mouse.advance(400'000);
  CHECK(take_all(mouse) == Bytes{0xAA, 0x00});
  CHECK(command(mouse, 0xF4) == Bytes{0xFA});
  return mouse;
}

} // namespace

TEST_CASE("A PS/2 mouse tests itself when it is reset", "[ps2_mouse]") {
  Ps2Mouse mouse = started();
  CHECK(command(mouse, 0xFF) == Bytes{0xFA});
  mouse.advance(100'000);
  CHECK_FALSE(mouse.has_byte());
  mouse.advance(300'000);
  CHECK(take_all(mouse) == Bytes{0xAA, 0x00});
  CHECK(command(mouse, 0xF2) == Bytes{0xFA, 0x00});
}

TEST_CASE("A PS/2 mouse reports what it has moved, up as positive", "[ps2_mouse]") {
  Ps2Mouse mouse = started();
  mouse.move(5, 3, Ps2Mouse::kLeft);
  mouse.advance(100);
  CHECK(take_all(mouse) == Bytes{0x29, 0x05, 0xFD});
  mouse.move(-5, -3, 0);
  mouse.advance(100);
  CHECK_FALSE(mouse.has_byte()); // not before a hundredth of a second has gone by
  mouse.advance(10'000);
  CHECK(take_all(mouse) == Bytes{0x18, 0xFB, 0x03});
  mouse.advance(100'000);
  CHECK_FALSE(mouse.has_byte());
}

TEST_CASE("A PS/2 mouse sends a long movement in several packets", "[ps2_mouse]") {
  Ps2Mouse mouse = started();
  mouse.move(300, 0, 0);
  mouse.advance(100);
  CHECK(take_all(mouse) == Bytes{0x08, 0xFF, 0x00});
  mouse.advance(20'000);
  CHECK(take_all(mouse) == Bytes{0x08, 45, 0x00});
}

TEST_CASE("A PS/2 mouse says how it has been set", "[ps2_mouse]") {
  Ps2Mouse mouse = started();
  CHECK(command(mouse, 0xE9) == Bytes{0xFA, 0x20, 2, 100});
  CHECK(command(mouse, 0xF3) == Bytes{0xFA});
  CHECK(command(mouse, 33) == Bytes{0xFE}); // there is no such rate
  CHECK(command(mouse, 200) == Bytes{0xFA});
  CHECK(command(mouse, 0xE8) == Bytes{0xFA});
  CHECK(command(mouse, 3) == Bytes{0xFA});
  CHECK(command(mouse, 0xE7) == Bytes{0xFA});
  mouse.move(0, 0, Ps2Mouse::kRight);
  CHECK(command(mouse, 0xE9) == Bytes{0xFA, 0x31, 3, 200});
  CHECK(command(mouse, 0xFE) == Bytes{200}); // the last byte again
  CHECK(command(mouse, 0xF6) == Bytes{0xFA});
  CHECK(command(mouse, 0xE9) == Bytes{0xFA, 0x01, 2, 100});
}

TEST_CASE("A PS/2 mouse in remote mode waits to be asked", "[ps2_mouse]") {
  Ps2Mouse mouse = started();
  CHECK(command(mouse, 0xF0) == Bytes{0xFA});
  mouse.move(7, 0, 0);
  mouse.advance(100'000);
  CHECK_FALSE(mouse.has_byte());
  CHECK(command(mouse, 0xEB) == Bytes{0xFA, 0x08, 0x07, 0x00});
}

TEST_CASE("A PS/2 mouse goes on from its saved state", "[ps2_mouse]") {
  Ps2Mouse mouse = started();
  mouse.move(9, 0, 0);
  mouse.advance(100);
  CHECK(mouse.take_byte() == 0x08);
  std::vector<std::uint8_t> state;
  auto writer = emu::StateArchive::writer(state);
  mouse.sync_state(writer);
  Ps2Mouse other;
  auto reader = emu::StateArchive::reader(state);
  other.sync_state(reader);
  CHECK(take_all(other) == Bytes{0x09, 0x00});
}

} // namespace vitrine::devices

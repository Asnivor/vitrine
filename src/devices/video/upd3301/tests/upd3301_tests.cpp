// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/upd3301/upd3301.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <vector>

TEST_CASE("NEC row DMA carries colour across decoration changes", "[pc88][upd3301]") {
  vitrine::devices::Upd3301 crt;
  crt.write(true, 0);
  for (int value : {0, 24, 7, 0, 0x41}) {
    crt.write(false, static_cast<std::uint8_t>(value));
  }
  crt.write(true, 0x20);
  crt.request(0);
  for (int value : {1, 1, 0, 0x58, 1, 4}) {
    REQUIRE(crt.requesting());
    crt.accept(static_cast<std::uint8_t>(value));
  }
  CHECK_FALSE(crt.requesting());
  crt.latch(0);
  std::array<std::uint8_t, 2048> font{};
  CHECK(crt.colour(1) == 2);
  CHECK(crt.pattern(0, 0, font, false) == 0xF0);
  CHECK(crt.pattern(1, 0, font, false) == 15);
  crt.request(1);
  crt.latch(1);
  CHECK((crt.status() & 8) != 0);
  CHECK((crt.status() & 8) == 0);
}

TEST_CASE("uPD3301 reset receives a five parameter format", "[pc88][upd3301]") {
  vitrine::devices::Upd3301 crt;
  CHECK_FALSE(crt.programmed());
  crt.write(true, 0);
  crt.write(false, 0);
  crt.write(false, 24);
  crt.write(false, 7);
  crt.write(false, 0);
  CHECK_FALSE(crt.programmed());

  // The fifth byte completes the reset format: 25 display rows and 8 character rasters per row.
  crt.write(false, 0x20);
  CHECK(crt.programmed());
  CHECK(crt.rows() == 25);
  CHECK(crt.height() == 8);
  CHECK(crt.retrace_rows() == 1);
}

TEST_CASE("uPD3301 status exposes ready and enabled until an acknowledgement", "[pc88][upd3301]") {
  vitrine::devices::Upd3301 crt;
  crt.write(true, 0);
  CHECK(crt.status() == 0x80); // Reset sets the ready flag.
  CHECK(crt.status() == 0x80);

  crt.write(true, 0x20);
  CHECK(crt.status() == 0x90); // Start sets ready and display enabled.
  CHECK(crt.status() == 0x90);

  crt.write(true, 0xA0);
  CHECK(crt.status() == 0x90); // Counters/acknowledge preserve ready and enabled.
}

TEST_CASE("uPD3301 underrun is read once and does not disable the row", "[pc88][upd3301]") {
  vitrine::devices::Upd3301 crt;
  crt.write(true, 0);
  for (int value : {0, 24, 7, 0, 0x20}) {
    crt.write(false, static_cast<std::uint8_t>(value));
  }
  crt.write(true, 0x20);
  crt.request(0);
  crt.latch(0);

  CHECK(crt.status() == 0x98); // Enabled plus the underrun bit.
  CHECK(crt.status() == 0x90); // Reading status clears the underrun bit, not ready or enabled.
  CHECK(crt.status() == 0x90);
}

TEST_CASE("uPD3301 resets partial format data when a new command starts", "[pc88][upd3301]") {
  vitrine::devices::Upd3301 crt;
  crt.write(true, 0);
  crt.write(false, 0);
  crt.write(false, 24);
  crt.write(true, 0x20); // Start interrupts the reset parameter sequence.
  for (int value : {0, 24, 7, 0, 0x20}) {
    crt.write(false, static_cast<std::uint8_t>(value));
  }

  CHECK_FALSE(crt.programmed());
  CHECK(crt.status() == 0x90);
}

TEST_CASE("uPD3301 row request excludes rows below and above the display range", "[pc88][upd3301]") {
  vitrine::devices::Upd3301 crt;
  crt.write(true, 0);
  for (int value : {0, 24, 7, 0, 0x20}) {
    crt.write(false, static_cast<std::uint8_t>(value));
  }
  crt.write(true, 0x20);
  crt.request(24);
  CHECK(crt.requesting());
  crt.request(25);
  CHECK_FALSE(crt.requesting());
}

TEST_CASE("uPD3301 replay matches after a state restore midway through DMA", "[pc88][upd3301]") {
  vitrine::devices::Upd3301 first;
  vitrine::devices::Upd3301 second;
  for (auto* crt : {&first, &second}) {
    crt->write(true, 0);
    for (int value : {0, 24, 7, 0, 0x20}) {
      crt->write(false, static_cast<std::uint8_t>(value));
    }
    crt->write(true, 0x20);
  }

  first.request(0);
  first.accept(0x41);
  std::vector<std::byte> state;
  auto writer = vitrine::emu::StateArchive::writer(state);
  first.sync_state(writer);
  auto reader = vitrine::emu::StateArchive::reader(state);
  second.sync_state(reader);

  first.accept(0x42);
  second.accept(0x42);
  first.latch(0);
  second.latch(0);

  std::array<std::uint8_t, 2048> font{};
  CHECK(first.pattern(0, 0, font, false) == second.pattern(0, 0, font, false));
  CHECK(first.pattern(1, 0, font, false) == second.pattern(1, 0, font, false));
  CHECK(first.status() == second.status());
}

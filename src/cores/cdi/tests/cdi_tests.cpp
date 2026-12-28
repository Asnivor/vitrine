// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The CD-i players: their second processor by itself, and the real ROM with discs where they are at hand. What the
// machine's parts do together is tested by tests/roms/cdi.

#include "cores/cdi/slave.h"
#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <string>
#include <vector>

using vitrine::cores::cdi::Slave;
using vitrine::cores::testing::check_replay;
using vitrine::cores::testing::TestMachine;

namespace {
constexpr int kClock = 15'000'000;
} // namespace

TEST_CASE("CD-i's 68HC05 answers questions", "[cdi]") {
  Slave slave(kClock, false);
  slave.write(3, 0xF6);
  CHECK(slave.read(2) == 0xF6);
  CHECK(slave.read(2) == 2); // 50 pictures
  CHECK(slave.read(2) == 0xFF);
  CHECK_FALSE(slave.interrupt());

  slave.set_disc(Slave::Disc::Data);
  for (const int value : {0xB0, 0, 0, 0}) {
    slave.write(3, static_cast<std::uint8_t>(value));
  }
  slave.run(kClock / 4 - 1);
  CHECK_FALSE(slave.interrupt());
  slave.run(1);
  CHECK(slave.interrupt());
  CHECK(slave.read(3) == 0xB0);
  CHECK_FALSE(slave.interrupt());
  CHECK(slave.read(3) == 0);
  CHECK(slave.read(3) == 2);
}

TEST_CASE("CD-i's pointing device tells where the pointer is", "[cdi]") {
  Slave slave(kClock, false);
  slave.poll(300, 200, 0);
  CHECK(slave.interrupt());
  CHECK(slave.read(0) == (0x08 | 300 >> 7));
  CHECK(slave.read(0) == (300 & 0x7F));
  CHECK(slave.read(0) == 200 >> 7);
  CHECK(slave.read(0) == (200 & 0x7F));
  slave.poll(0, 0, 0);
  CHECK_FALSE(slave.interrupt()); // nothing new
  slave.poll(-1000, 0, 1);
  CHECK(slave.read(0) == 0x18);
  CHECK(slave.read(0) == 0);
}

TEST_CASE("CD-i's volume goes to the sound chip in four ways", "[cdi]") {
  Slave slave(kClock, false);
  for (const int value : {0xC0, 0, 0x2C, 0}) {
    CHECK(slave.write(2, static_cast<std::uint8_t>(value)) == Slave::Request::None);
  }
  CHECK(slave.write(2, 0x80) == Slave::Request::Attenuate);
  CHECK(slave.attenuation() == std::array<std::uint8_t, 4>{0xFF, 0x02, 0xFF, 0});
  CHECK(slave.write(2, 0x82) == Slave::Request::Mute);
}

TEST_CASE("CD-i: discs start from the menu (local)", "[cdi]") {
  for (const char* disc : {"Tetris (USA, Europe).chd", "Pinball (World).chd"}) {
    for (const char* model : {"cdi220", "cdi200"}) {
      INFO(disc << " on " << model);
      TestMachine machine("cdi", model);
      machine.insert_file("cdrom", vitrine::cores::testing::kLocalData / "consoles/cdi" / disc);
      machine.run(690);
      const auto menu = machine.picture();
      machine.press({"P1 Button 1"}, 10); // the pointer is on "Play CD-i"
      machine.run(1700);
      CHECK(machine.lit_pixels() > 20'000);
      CHECK(machine.rows_changed(menu) > 200);
    }
  }
}

TEST_CASE("CD-i players' own menu (local)", "[cdi]") {
  for (const char* model : {"cdi220", "cdi200"}) {
    INFO(model);
    TestMachine machine("cdi", model);
    machine.run(900);
    CHECK(machine.lit_pixels() > 20'000);
    check_replay(machine, 60, [](int frame) {
      return frame % 20 < 10 ? std::vector<std::string>{"P1 Right"} : std::vector<std::string>{"P1 Down"};
    });
  }
}

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Virtual Boy with its cartridges (local). Its own test cartridge is in tests/roms/vboy.

#include "cores/shared/tests/test_machine.h"
#include "cores/vboy/ports.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

using namespace vitrine;
using cores::testing::TestMachine;

namespace {

const std::filesystem::path kOurs = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/roms/vboy/vboy.vb";
const std::filesystem::path kCartridges = cores::testing::kLocalData / "consoles/vboy/unpacked";

} // namespace

TEST_CASE("Virtual Boy: the timer asks after as many ticks as it was given, and one", "[vboy]") {
  constexpr int kTick = 400; // clocks in 20 microseconds
  cores::vboy::Timer timer;
  timer.write_reload(true, 0);
  timer.write_reload(false, 3);
  timer.write_control(0x19); // on, fast, with its interrupt
  timer.advance(3 * kTick - 1);
  CHECK_FALSE(timer.interrupt());
  timer.advance(1);
  CHECK(timer.interrupt());
  CHECK((timer.control() & 2) != 0);
  timer.write_control(0x1D); // at nought it can't be cleared while it runs
  CHECK(timer.interrupt());
  timer.advance(kTick);
  CHECK(timer.counter(false) == 3);
  timer.write_control(0x1D);
  CHECK_FALSE(timer.interrupt());
  timer.advance(3 * kTick);
  CHECK(timer.interrupt());
  timer.write_control(0x11); // without the interrupt it doesn't ask
  CHECK_FALSE(timer.interrupt());
}

TEST_CASE("Virtual Boy: the pad, by the console's clock and by the program's", "[vboy]") {
  constexpr std::uint16_t kHeld = 0x1006;
  cores::vboy::PadPort pad;
  CHECK(pad.write_control(0x84, kHeld));
  CHECK((pad.control() & 2) != 0);
  pad.advance(10'239);
  CHECK(pad.data(true) == 0);
  pad.advance(1);
  CHECK((pad.control() & 2) == 0);
  CHECK(pad.data(true) == 0x10);
  CHECK(pad.data(false) == 0x06);

  CHECK(pad.write_control(0xA0, 0x8002));
  for (int bit = 0; bit < 16; ++bit) {
    CHECK(pad.data(true) == 0x10);
    pad.write_control(0x90, 0);
    pad.write_control(0x80, 0);
  }
  CHECK(pad.data(true) == 0x80);
}

TEST_CASE("Virtual Boy: the pad reports a flat battery", "[vboy]") {
  cores::vboy::PadPort pad;
  constexpr std::uint16_t kFull = 0x0002;
  constexpr std::uint16_t kLow = 0x0003;
  pad.write_control(0x84, kFull);
  pad.advance(10'240);
  CHECK(pad.data(false) == 0x02);
  pad.write_control(0x84, kLow);
  pad.advance(10'240);
  CHECK(pad.data(false) == 0x03);
}

TEST_CASE("Virtual Boy: a byte for a cable that isn't there", "[vboy]") {
  cores::vboy::LinkPort link;
  CHECK(link.read(0) == 0x6D);
  CHECK(link.read(1) == 0xFF);
  link.write(0, 0x04);
  CHECK((link.read(0) & 2) != 0);
  link.advance(3'200);
  CHECK((link.read(0) & 2) == 0);
  CHECK(link.interrupt());
  link.write(0, 0x80);
  CHECK_FALSE(link.interrupt());
  link.write(0, 0x94); // somebody else's clock never comes
  link.advance(1'000'000);
  CHECK((link.read(0) & 2) != 0);
}

TEST_CASE("Virtual Boy: the same after going back to a state", "[vboy][determinism]") {
  TestMachine machine("vboy", "");
  machine.insert_file("cartridge", kOurs);
  cores::testing::check_replay(machine, 200, [](int frame) {
    return frame % 20 < 8 ? std::vector<std::string>{"P1 A", "P1 L Up"} : std::vector<std::string>{"P1 R Left"};
  });
}

// The cartridges are shared out among some tests, which can run side by side.
static void play_cartridges(int part) {
  constexpr int kParts = 4;
  std::error_code none;
  int number = 0;
  for (const auto& entry : std::filesystem::directory_iterator(kCartridges, none)) {
    if (entry.path().extension() != ".vb") {
      continue;
    }
    if (number++ % kParts != part) {
      continue;
    }
    DYNAMIC_SECTION(entry.path().stem().string()) {
      TestMachine machine("vboy", "");
      machine.insert_file("cartridge", entry.path());
      machine.run(500);
      const auto before = machine.picture();
      for (int press = 0; press < 8; ++press) {
        machine.press({"P1 Start"}, 10, 100);
        machine.press({"P1 A"}, 10, 100);
      }
      CHECK(machine.rows_changed(before) > 8);
    }
  }
}

TEST_CASE("Virtual Boy: the cartridges start and take their controls (1 of 4)", "[vboy]") { play_cartridges(0); }
TEST_CASE("Virtual Boy: the cartridges start and take their controls (2 of 4)", "[vboy]") { play_cartridges(1); }
TEST_CASE("Virtual Boy: the cartridges start and take their controls (3 of 4)", "[vboy]") { play_cartridges(2); }
TEST_CASE("Virtual Boy: the cartridges start and take their controls (4 of 4)", "[vboy]") { play_cartridges(3); }

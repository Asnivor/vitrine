// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/tms5501/tms5501.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <vector>

namespace {

constexpr int kClock = 1'996'800;
constexpr std::int64_t kBit = kClock / 9600;

struct Lines {
  std::vector<std::int64_t> falls;
  bool level = true;
  std::uint8_t outputs = 0;
  vitrine::devices::Tms5501<Lines>* loop = nullptr; // the chip whose input the output is wired to

  void serial_output(bool now_high, std::int64_t now) {
    if (level && !now_high) {
      falls.push_back(now);
    }
    level = now_high;
    if (loop != nullptr) {
      loop->serial_input(now_high, now);
    }
  }
  std::uint8_t external_inputs() { return 0x5A; }
  void external_outputs(std::uint8_t value) { outputs = value; }
};
using Chip = vitrine::devices::Tms5501<Lines>;

} // namespace

TEST_CASE("TMS5501 timers and interrupts", "[tms5501]") {
  Lines lines;
  Chip chip(lines, kClock);
  chip.power_on(0);
  chip.write(4, 0x08, 0);
  chip.write(8, 0x03, 0);
  CHECK_FALSE(chip.interrupt());

  chip.write(9, 2, 0);
  chip.write(10, 1, 0);
  chip.run_to(127);
  CHECK_FALSE(chip.interrupt());
  chip.run_to(128);
  CHECK(chip.interrupt());
  CHECK(chip.vector() == 0xCF);
  chip.run_to(256);
  CHECK(chip.acknowledge() == 0xC7); // the first timer goes before the second
  CHECK(chip.acknowledge() == 0xCF);
  CHECK_FALSE(chip.interrupt());

  chip.write(9, 0, 300);
  CHECK(chip.interrupt());
  CHECK((chip.read(3, 300) & 0x20) != 0);
  CHECK(chip.read(2, 300) == 0xC7);

  chip.write(8, 0x04, 300);
  chip.set_sense(true);
  chip.set_sense(true);
  CHECK(chip.acknowledge() == 0xD7);
  CHECK_FALSE(chip.interrupt());
}

TEST_CASE("TMS5501 ports", "[tms5501]") {
  Lines lines;
  Chip chip(lines, kClock);
  chip.power_on(0);
  chip.write(7, 0xA5, 0);
  CHECK(lines.outputs == 0xA5);
  CHECK(chip.read(1, 0) == 0x5A);
}

TEST_CASE("TMS5501 serial port", "[tms5501]") {
  Lines lines;
  Lines receiver_lines;
  Chip chip(lines, kClock);
  Chip receiver(receiver_lines, kClock);
  lines.loop = &receiver;
  receiver.power_on(0);
  chip.power_on(0);
  std::int64_t bit = kBit;
  std::uint8_t command = 0;
  SECTION("9600 baud") {}
  SECTION("eight times as fast") {
    bit = kBit / 8;
    command = 0x10;
  }
  for (Chip* each : {&chip, &receiver}) {
    each->write(4, command, 0);
    each->write(5, 0xC0, 0);
  }
  lines.falls.clear();

  chip.write(6, 0x55, 1000);
  CHECK((chip.read(3, 1000) & 0x10) != 0); // the buffer is free at once: the byte is on its way
  chip.write(6, 0xC3, 1000);
  CHECK((chip.read(3, 1000) & 0x10) == 0);
  REQUIRE_FALSE(lines.falls.empty());
  CHECK(lines.falls.front() == 1000);

  chip.run_to(1000 + bit * 10);
  receiver.run_to(1000 + bit * 10);
  CHECK((receiver.read(3, 1000 + bit * 10) & 0x08) != 0);
  CHECK(receiver.read(0, 1000 + bit * 10) == 0x55);
  chip.run_to(1000 + bit * 20);
  receiver.run_to(1000 + bit * 20);
  CHECK(receiver.read(0, 1000 + bit * 20) == 0xC3);
  CHECK((receiver.read(3, 1000 + bit * 20) & 0x0B) == 0);

  // a line held low is a byte without its stop bit
  chip.write(4, static_cast<std::uint8_t>(command | 0x02), 100'000);
  receiver.run_to(110'000);
  CHECK((receiver.read(3, 110'000) & 0x09) == 0x09);
}

TEST_CASE("TMS5501 input 7 interrupts in timer 5's place", "[tms5501]") {
  Lines lines;
  Chip chip(lines, kClock);
  chip.power_on(0);
  chip.write(8, 0x80, 0);
  chip.write(4, 0x08, 0);
  chip.set_input7(true);
  CHECK_FALSE(chip.interrupt()); // the timer has the place
  chip.set_input7(false);

  chip.write(4, 0x0C, 0);
  chip.write(13, 1, 0);
  chip.run_to(1000);
  CHECK_FALSE(chip.interrupt()); // and now the input
  chip.set_input7(true);
  CHECK(chip.acknowledge() == 0xFF);
  chip.set_input7(true);
  CHECK_FALSE(chip.interrupt()); // only its rise
}

TEST_CASE("TMS5501 timer loads in 128-clock units", "[tms5501]") {
  Lines lines;
  Chip chip(lines, kClock);
  chip.power_on(0);
  chip.write(4, 0x08, 0);
  chip.write(8, 0x01, 0);
  chip.write(9, 2, 0);

  chip.run_to(255);
  CHECK_FALSE(chip.interrupt());
  chip.run_to(256);
  CHECK(chip.interrupt());
  CHECK(chip.vector() == 0xC7); // timer 1 is interrupt level 0
  CHECK(chip.acknowledge() == 0xC7);
  CHECK_FALSE(chip.interrupt());

  chip.write(9, 0, 300);
  CHECK(chip.interrupt());
  CHECK(chip.acknowledge() == 0xC7);
}

TEST_CASE("TMS5501 serial transmit state resumes alike after restoration", "[tms5501]") {
  Lines original_lines;
  Chip original(original_lines, kClock);
  original.power_on(0);
  original.write(4, 0x08, 0);
  original.write(5, 0xC0, 0);
  original.write(6, 0x55, 1000);

  original.run_to(1000 + kBit * 3);
  std::vector<std::byte> state;
  {
    auto archive = vitrine::emu::StateArchive::writer(state);
    original.sync_state(archive);
  }

  Lines restored_lines;
  Chip restored(restored_lines, kClock);
  restored.power_on(0);
  {
    auto archive = vitrine::emu::StateArchive::reader(state);
    restored.sync_state(archive);
    archive.finish();
  }

  original.run_to(1000 + kBit * 11);
  restored.run_to(1000 + kBit * 11);
  CHECK(restored_lines.level == original_lines.level);
  CHECK((restored.read(3, 1000 + kBit * 11) & 0x10) != 0);
  CHECK((original.read(3, 1000 + kBit * 11) & 0x10) != 0);
}

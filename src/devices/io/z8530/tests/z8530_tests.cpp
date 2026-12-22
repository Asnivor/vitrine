// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/z8530/z8530.h"

#include <catch2/catch_test_macros.hpp>
#include <vector>

using vitrine::devices::Z8530;

namespace {

constexpr int kA = Z8530::kChannelA;
constexpr int kB = Z8530::kChannelB;

void set(Z8530& chip, int channel, int reg, int value) {
  chip.write_control(channel, static_cast<std::uint8_t>(reg < 8 ? reg : 0x08 | (reg & 7)));
  chip.write_control(channel, static_cast<std::uint8_t>(value));
}

int get(Z8530& chip, int channel, int reg) {
  chip.write_control(channel, static_cast<std::uint8_t>(reg));
  return chip.read_control(channel);
}

} // namespace

TEST_CASE("Z8530 receives on channel B with its status in the vector", "[x68000][z8530]") {
  Z8530 chip;
  chip.reset();
  set(chip, kB, 2, 0x50);
  set(chip, kA, 9, 0x09);
  set(chip, kB, 1, 0x10);
  chip.receive(kB, 0x11);
  CHECK_FALSE(chip.irq());
  set(chip, kB, 3, 0xC1);
  chip.receive(kB, 0x12);
  chip.receive(kB, 0x34);
  REQUIRE(chip.irq());
  CHECK(get(chip, kA, 3) == 0x04);
  CHECK(chip.acknowledge() == 0x54);
  CHECK_FALSE(chip.irq());
  CHECK((chip.read_control(kB) & 1) != 0);
  CHECK(chip.read_data(kB) == 0x12);
  // Return from service: the second byte is still waiting.
  chip.write_control(kB, 0x38);
  CHECK(chip.irq());
  CHECK(chip.read_data(kB) == 0x34);
  CHECK_FALSE(chip.irq());
  CHECK((chip.read_control(kB) & 1) == 0);
}

TEST_CASE("Z8530 times its transmitter and raises its interrupt", "[x68000][z8530]") {
  Z8530 chip;
  chip.reset();
  set(chip, kA, 9, 0x09);
  set(chip, kA, 4, 0x44); // x16, one stop bit
  set(chip, kA, 5, 0x68); // 8 bits, on
  set(chip, kA, 12, 14);  // 5 MHz / 2 / 16 / 16 = 9766 baud
  set(chip, kA, 1, 0x02);
  chip.write_data(kA, 0x55);
  CHECK((chip.read_control(kA) & 4) == 0);
  chip.advance(1);
  CHECK((chip.read_control(kA) & 4) != 0);
  CHECK(chip.irq());
  CHECK(chip.acknowledge() == 0x08);
  chip.write_control(kA, 0x28);
  chip.write_control(kA, 0x38);
  CHECK_FALSE(chip.irq());
  CHECK((get(chip, kA, 1) & 1) == 0);
  chip.advance(5119);
  CHECK((get(chip, kA, 1) & 1) == 0);
  chip.advance(1);
  CHECK((get(chip, kA, 1) & 1) != 0);
}

TEST_CASE("Z8530 latches a modem line change", "[x68000][z8530]") {
  Z8530 chip;
  chip.reset();
  set(chip, kA, 9, 0x09);
  set(chip, kA, 15, 0x08);
  set(chip, kA, 1, 0x01);
  chip.set_dcd(kA, true);
  CHECK(chip.irq());
  chip.set_dcd(kA, false);
  CHECK((chip.read_control(kA) & 8) != 0);
  chip.write_control(kA, 0x10);
  CHECK((chip.read_control(kA) & 8) == 0);
  CHECK_FALSE(chip.irq());
  set(chip, kB, 5, 0x02);
  CHECK(chip.rts(kB));
}

TEST_CASE("Z8530 state round trip", "[x68000][z8530]") {
  Z8530 chip;
  chip.reset();
  set(chip, kA, 9, 0x09);
  set(chip, kB, 1, 0x10);
  set(chip, kB, 3, 0xC1);
  chip.receive(kB, 0x77);
  std::vector<std::byte> bytes;
  auto writer = vitrine::emu::StateArchive::writer(bytes);
  chip.sync_state(writer);
  Z8530 other;
  auto reader = vitrine::emu::StateArchive::reader(bytes);
  other.sync_state(reader);
  CHECK(other.irq());
  CHECK(other.read_data(kB) == 0x77);
}

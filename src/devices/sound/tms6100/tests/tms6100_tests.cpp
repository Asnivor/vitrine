// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/tms6100/tms6100.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <vector>

using vitrine::devices::Tms6100;

namespace {

// A command is taken when its line goes high.
void clock_command(Tms6100& rom, std::uint8_t m0, std::uint8_t m1, std::uint8_t nibble = 0) {
  rom.m0(false);
  rom.m1(false);
  rom.clk(true);
  rom.clk(false);
  rom.m0(m0 != 0);
  rom.m1(m1 != 0);
  rom.add(nibble);
  rom.clk(true);
  rom.clk(false);
}

void load_address(Tms6100& rom, std::uint32_t address) {
  clock_command(rom, 1, 0); // the read bit that starts an address afresh
  for (int nibble = 0; nibble < 5; ++nibble) {
    // 5 nibbles carry the 14-bit address and the 2 chip-select bits above it.
    clock_command(rom, 0, 1, static_cast<std::uint8_t>((address >> (4 * nibble)) & 0x0F));
  }
}

} // namespace

TEST_CASE("TMS6100 Load Address loads five nibbles, least significant first", "[tms6100]") {
  Tms6100 rom(std::vector<std::uint8_t>(0x4000, 0));
  rom.reset();
  load_address(rom, 0xC123);
  // The low nibble is the first nibble; it must survive the five-write sequence.
  CHECK(rom.address() == 0xC123);
}

TEST_CASE("TMS6100 Read Bit emits the least significant bit first and advances a byte", "[tms6100]") {
  std::vector<std::uint8_t> image(0x4000, 0);
  image[0x123] = 0x81;
  Tms6100 rom(std::move(image));
  rom.reset();
  load_address(rom, 0x123);
  clock_command(rom, 1, 0); // the first one after an address reads nothing
  CHECK(rom.address() == 0x123);
  clock_command(rom, 1, 0);
  CHECK(rom.data_line());
  for (int i = 0; i < 7; ++i) {
    clock_command(rom, 1, 0);
  }
  CHECK(rom.address() == 0x124); // a byte done
  CHECK(rom.data_line());        // bit 7
}

TEST_CASE("TMS6100 Read and Branch replaces the low 14 bits from two bytes", "[tms6100]") {
  std::vector<std::uint8_t> image(0x4000, 0);
  image[0x123] = 0x34;
  image[0x124] = 0x12;
  Tms6100 rom(std::move(image));
  rom.reset();
  load_address(rom, 0x123);
  clock_command(rom, 1, 1); // Read and Branch
  CHECK(rom.address() == 0x1234);
}

TEST_CASE("TMS6100 fitted ROM zeroes and missing ROM high data line", "[tms6100]") {
  Tms6100 fitted(std::vector<std::uint8_t>(0x4000, 0));
  fitted.reset();
  load_address(fitted, 0x123);
  clock_command(fitted, 1, 0);
  CHECK_FALSE(fitted.data_line());
  Tms6100 missing({});
  missing.reset();
  clock_command(missing, 1, 0);
  CHECK(missing.data_line());
}

TEST_CASE("TMS6100 reset and state round-trip preserve a mid-read position", "[tms6100]") {
  std::vector<std::uint8_t> image(0x4000, 0);
  image[0x123] = 0xA5;
  Tms6100 a(std::move(image));
  load_address(a, 0x123);
  clock_command(a, 1, 0);
  clock_command(a, 1, 0);
  std::vector<std::byte> bytes;
  auto writer = vitrine::emu::StateArchive::writer(bytes);
  a.sync_state(writer);
  Tms6100 b(std::vector<std::uint8_t>(0x4000, 0));
  auto reader = vitrine::emu::StateArchive::reader(bytes);
  b.sync_state(reader);
  for (int i = 0; i < 6; ++i) {
    clock_command(a, 1, 0);
    clock_command(b, 1, 0);
  }
  CHECK(b.address() == a.address());
  CHECK(b.data_line() == a.data_line());
  a.reset();
  CHECK(a.address() == 0);
  CHECK(a.data_line() == false);
}

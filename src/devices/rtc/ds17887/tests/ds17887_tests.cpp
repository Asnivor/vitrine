// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The DS17887 as software reads it: the clock counting from its fixed start, bank 0's upper RAM, bank 1's model byte,
// serial number, CRC and century, the extended RAM through its address and data registers (burst mode counting on),
// and a state carried over.

#include "devices/rtc/ds17887/ds17887.h"

#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <vector>

using vitrine::devices::Ds17887;

namespace {

std::uint8_t peek(Ds17887& c, std::uint8_t reg) {
  c.set_address(reg);
  return c.read();
}

void poke(Ds17887& c, std::uint8_t reg, std::uint8_t value) {
  c.set_address(reg);
  c.write(value);
}

void seconds(Ds17887& c, int n) {
  for (long i = 0; i < 1'000'000L * n; ++i) {
    c.tick();
  }
}

} // namespace

TEST_CASE("DS17887: the clock starts at 1990-01-01 and counts seconds", "[ds17887]") {
  Ds17887 c;
  CHECK(peek(c, 9) == 0x90);  // the year, BCD
  CHECK(peek(c, 8) == 0x01);
  CHECK(peek(c, 7) == 0x01);
  CHECK(peek(c, 6) == 0x02);  // Monday
  CHECK(peek(c, 0x0D) == 0x80);  // the battery is good
  seconds(c, 3);
  CHECK(peek(c, 0) == 0x03);
}

TEST_CASE("DS17887: bank 0's upper RAM and bank 1's extended registers", "[ds17887]") {
  Ds17887 c;
  poke(c, 0x45, 0xA5);  // bank 0: RAM
  CHECK(peek(c, 0x45) == 0xA5);
  poke(c, 0x20, 0x5A);  // the RAM both banks share
  poke(c, 0x0A, 0x30);  // DV0: bank 1
  CHECK(peek(c, 0x20) == 0x5A);
  CHECK(peek(c, 0x40) == Ds17887::kModel);
  CHECK(peek(c, 0x41) == 0x11);
  CHECK(peek(c, 0x46) == 0x66);
  // Dallas's CRC over the model and the serial number: the 7 bytes and the CRC together leave a CRC of 0
  std::uint8_t crc = 0;
  for (int reg = 0x40; reg <= 0x47; ++reg) {
    std::uint8_t b = peek(c, static_cast<std::uint8_t>(reg));
    for (int i = 0; i < 8; ++i) {
      const bool mix = ((crc ^ b) & 1) != 0;
      crc = static_cast<std::uint8_t>(crc >> 1);
      if (mix) {
        crc ^= 0x8C;
      }
      b = static_cast<std::uint8_t>(b >> 1);
    }
  }
  CHECK(crc == 0);
  CHECK(peek(c, 0x48) == 0x19);  // the century
  poke(c, 0x40, 0x00);           // the model byte is in ROM
  CHECK(peek(c, 0x40) == Ds17887::kModel);
  CHECK(peek(c, 0x45) == 0x55);  // bank 1 here: the serial number, not bank 0's RAM
}

TEST_CASE("DS17887: the extended RAM, with burst mode", "[ds17887]") {
  Ds17887 c;
  poke(c, 0x0A, 0x30);
  poke(c, 0x50, 0xFE);
  poke(c, 0x51, 0x1F);  // &1FFE
  poke(c, 0x4A, 0x20);  // burst mode: the address counts on
  poke(c, 0x53, 0x12);
  poke(c, 0x53, 0x34);
  poke(c, 0x53, 0x56);  // &2000: beyond the 8K, lost
  CHECK(peek(c, 0x50) == 0x01);
  CHECK(peek(c, 0x51) == 0x20);
  poke(c, 0x4A, 0x00);
  poke(c, 0x50, 0xFE);
  poke(c, 0x51, 0x1F);
  CHECK(peek(c, 0x53) == 0x12);
  CHECK(peek(c, 0x53) == 0x12);  // (no burst: the address stays)
  poke(c, 0x50, 0xFF);
  CHECK(peek(c, 0x53) == 0x34);
  poke(c, 0x50, 0x00);
  poke(c, 0x51, 0x20);
  CHECK(peek(c, 0x53) == 0xFF);
}

TEST_CASE("DS17887: a state carries the clock, the bank and the RAM over", "[ds17887]") {
  Ds17887 a;
  poke(a, 0x0A, 0x30);
  poke(a, 0x50, 0x10);
  poke(a, 0x53, 0x77);
  seconds(a, 2);
  std::vector<std::byte> bytes;
  {
    auto w = vitrine::emu::StateArchive::writer(bytes);
    a.sync_state(w);
  }
  Ds17887 b;
  {
    auto r = vitrine::emu::StateArchive::reader(bytes);
    b.sync_state(r);
  }
  CHECK(peek(b, 0x53) == 0x77);  // bank 1 still selected, the address kept
  poke(b, 0x0A, 0x20);
  CHECK(peek(b, 0) == 0x02);
}

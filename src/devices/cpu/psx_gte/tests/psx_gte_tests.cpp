// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
#include "devices/cpu/psx_gte/psx_gte.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>

namespace {
using vitrine::devices::PsxGte;

TEST_CASE("GTE register extensions, aliases and flags", "[psx][gte]") {
  PsxGte gte;
  gte.write(58, 0x8001);
  CHECK(gte.read(58) == 0xffff8001);
  gte.write(19, 0xffff8001);
  CHECK(gte.read(19) == 0x8001);
  gte.write(28, 0x7c1f);
  CHECK(gte.read(9) == 3968);
  CHECK(gte.read(10) == 0);
  CHECK(gte.read(29) == 0x7c1f);
  gte.write(30, 0xffe00000);
  CHECK(gte.read(31) == 11);
  gte.write(63, 0x80401fff);
  CHECK(gte.read(63) == 0x00401000);
  gte.write(63, 0x00800000);
  CHECK(gte.read(63) == 0x80800000);
}

TEST_CASE("GTE projects three vertices then measures their signed area", "[psx][gte]") {
  PsxGte gte;
  for (unsigned i = 0; i < 3; ++i) {
    gte.write(32 + 2 * i, 4096); // Identity rotation, 12 fractional bits.
    gte.write(2 * i + 1, 256);
  }
  gte.write(58, 256);
  gte.write(2, 12);
  gte.write(4, 9 << 16);
  CHECK(gte.command(0x80030) == 23);
  CHECK(gte.read(12) == 0);
  CHECK(gte.read(13) == 12);
  CHECK(gte.read(15) == (9 << 16));
  CHECK(gte.read(63) == 0);
  CHECK(gte.command(6) == 8);
  CHECK(gte.read(24) == 108);
  gte.write(58, 512);
  gte.command(0x80001);
  CHECK(gte.read(63) == 0x80020000);
}

TEST_CASE("GTE commands that Sony didn't document", "[psx][gte]") {
  const auto after = [](unsigned opcode) {
    PsxGte gte;
    for (unsigned at = 0; at < 63; ++at) {
      gte.write(at, at * 0x01234567);
    }
    const unsigned clocks = gte.command(0x80000 | opcode);
    std::array<std::uint32_t, 65> state{clocks};
    for (unsigned at = 0; at < 64; ++at) {
      state[at + 1] = gte.read(at);
    }
    return state;
  };
  CHECK((after(0x00) == after(0x01)));
  CHECK((after(0x1A) == after(0x29)));
  CHECK((after(0x02) == after(0x3C)));
  CHECK(after(0x02)[0] == 1);
  CHECK(after(0x02)[64] == 0);
}

TEST_CASE("GTE RGB FIFO depth cue and code byte", "[psx][gte]") {
  PsxGte gte;
  gte.write(6, 0x30000000);
  gte.write(20, 0x123456);
  gte.write(21, 0xabcdef);
  gte.write(22, 0xff00ff);
  CHECK(gte.command(0x8002a) == 17);
  CHECK(gte.read(20) == 0x30123456);
  CHECK(gte.read(21) == 0x30abcdef);
  CHECK(gte.read(22) == 0x30ff00ff);
  CHECK(gte.read(63) == 0);
}

TEST_CASE("GTE saturation keeps MAC precision and clears flags on the next command", "[psx][gte]") {
  PsxGte gte;
  gte.write(9, 0x8000);
  CHECK(gte.command(0x28) == 5);
  CHECK(gte.read(9) == 32767);
  CHECK(gte.read(25) == 0x40000000);
  CHECK(gte.read(63) == 0x81000000);
  gte.command(0x2d);
  CHECK(gte.read(63) == 0);
}

} // namespace

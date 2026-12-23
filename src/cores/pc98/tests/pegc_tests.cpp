// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/pc98/pegc.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>

namespace vitrine::cores::pc98 {
namespace {

// Offsets in the page at E0000.
constexpr std::uint32_t kBank1 = 0x006;
constexpr std::uint32_t kPlanes = 0x100;
constexpr std::uint32_t kLinear = 0x102;
constexpr std::uint32_t kPlanesKept = 0x104;
constexpr std::uint32_t kOperation = 0x108;
constexpr std::uint32_t kDotsWritten = 0x10C;
constexpr std::uint32_t kLength = 0x110;
constexpr std::uint32_t kSourceShift = 0x112;
constexpr std::uint32_t kTargetShift = 0x113;
constexpr std::uint32_t kColour1 = 0x114;
constexpr std::uint32_t kColour2 = 0x118;

void set16(Pegc& pegc, std::uint32_t offset, int value) {
  pegc.write_register(offset, static_cast<std::uint8_t>(value));
  pegc.write_register(offset + 1, static_cast<std::uint8_t>(value >> 8));
}

// The planes, ready to write `dots` at a time.
void use_planes(Pegc& pegc, int operation, int dots) {
  pegc.reset();
  pegc.write_register(kPlanes, 1);
  set16(pegc, kOperation, operation);
  set16(pegc, kDotsWritten, 0xFFFF);
  set16(pegc, kLength, dots - 1);
}

} // namespace

TEST_CASE("The PC-9821's 256-colour memory is reached through two windows", "[pc98][pegc]") {
  Pegc pegc;
  pegc.reset();
  CHECK(pegc.write_register(kBank1, 0x13)); // sixteen banks
  CHECK(pegc.read_register(kBank1) == 3);
  pegc.write8(Pegc::kWindowBytes + 5, 0x5A);
  CHECK(pegc.data()[3 * Pegc::kWindowBytes + 5] == 0x5A);
  pegc.write16(6, 0x1234);
  CHECK(pegc.data()[6] == 0x34);
  CHECK(pegc.data()[7] == 0x12);
  CHECK(pegc.read16(6) == 0x1234);
  CHECK(pegc.read8(2 * Pegc::kWindowBytes) == 0xFF);
  CHECK_FALSE(pegc.linear());
  CHECK(pegc.write_register(kLinear, 1));
  CHECK(pegc.linear());
}

TEST_CASE("The PC-9821's planes draw the processor's dots in two colours", "[pc98][pegc]") {
  Pegc pegc;
  // The source is the processor's; where it is 1 the operand is colour 1, elsewhere colour 2; the result is the
  // operand.
  use_planes(pegc, 0x1000 | 0x0100 | 3 << 10 | 0xAA, 16);
  pegc.write_register(kColour1, 0x9C);
  pegc.write_register(kColour2, 0x21);
  pegc.write16(2, 0x8001); // the first byte's last dot and the second's first
  for (std::uint32_t dot = 0; dot < 16; ++dot) {
    CAPTURE(dot);
    CHECK(pegc.data()[16 + dot] == (dot == 7 || dot == 8 ? 0x9C : 0x21));
  }
  CHECK(pegc.data()[15] == 0);
  CHECK(pegc.data()[32] == 0);

  // Planes that are kept, and dots that are not written.
  pegc.write_register(kPlanesKept, 0x0F);
  set16(pegc, kDotsWritten, 0x00FF);
  pegc.write16(2, 0xFFFF);
  CHECK(pegc.data()[16] == 0x91);
  CHECK(pegc.data()[23] == 0x9C);
  CHECK(pegc.data()[31] == 0x21);
}

TEST_CASE("The PC-9821's planes copy dots with a shift at each end", "[pc98][pegc]") {
  Pegc pegc;
  use_planes(pegc, 0, 8);
  for (std::uint32_t dot = 0; dot < 16; ++dot) {
    pegc.data()[dot] = static_cast<std::uint8_t>(0x40 + dot);
  }
  pegc.write_register(kSourceShift, 4);
  pegc.write_register(kTargetShift, 8);
  static_cast<void>(pegc.read16(0));
  pegc.write16(4, 0);
  for (std::uint32_t dot = 0; dot < 16; ++dot) {
    CAPTURE(dot);
    CHECK(pegc.data()[32 + dot] == (dot < 8 ? 0 : 0x40 + 4 + dot - 8));
  }
}

TEST_CASE("Reading the PC-9821's planes says which dots are colour 1", "[pc98][pegc]") {
  Pegc pegc;
  use_planes(pegc, 0x0100, 16);
  pegc.write_register(kColour1, 0x35);
  std::fill_n(pegc.data(), 16, std::uint8_t{0x35});
  pegc.data()[2] = 0x34;
  pegc.data()[9] = 0x75;
  CHECK(pegc.read16(0) == (0xFFFF & ~(1 << 2) & ~(1 << 9)));
  pegc.write_register(kPlanesKept, 0x01); // left out of the comparison
  CHECK(pegc.read16(0) == (0xFFFF & ~(1 << 9)));
}

} // namespace vitrine::cores::pc98

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/nvram/i28f008sa/i28f008sa.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>

using vitrine::devices::I28f008sa;

namespace {

constexpr std::uint32_t kHz = 1'000'000;

} // namespace

TEST_CASE("The 28F008SA identifies itself and reads its array", "[i28f008sa]") {
  I28f008sa chip(kHz);
  const std::array<std::uint8_t, 2> image{0x12, 0x34};
  chip.load(image, 0x20000);
  CHECK(chip.read(0x20000) == 0x12);
  chip.write(0, 0x90);
  CHECK_FALSE(chip.reads_array());
  CHECK(chip.read(0) == I28f008sa::kManufacturer);
  CHECK(chip.read(1) == I28f008sa::kDevice);
  chip.write(0, 0xFF);
  CHECK(chip.read(0x20001) == 0x34);
  CHECK(chip.read(0) == 0xFF);
}

TEST_CASE("The 28F008SA programs a byte in its time and only clears bits", "[i28f008sa]") {
  I28f008sa chip(kHz);
  chip.set_vpp(true);
  chip.write(0x100, 0x40);
  chip.write(0x100, 0x5A);
  CHECK(chip.read(0) == 0);
  chip.advance(7);
  CHECK(chip.read(0) == 0);
  chip.advance(1);
  CHECK(chip.read(0) == I28f008sa::kReady);
  chip.write(0, 0xFF);
  CHECK(chip.read(0x100) == 0x5A);
  CHECK(chip.written());

  chip.write(0x100, 0x10);
  chip.write(0x100, 0xFF);
  chip.advance(8);
  CHECK(chip.read(0) == (I28f008sa::kReady | I28f008sa::kProgramError));
  chip.write(0, 0x50);
  CHECK(chip.read(0) == I28f008sa::kReady);
  chip.write(0, 0xFF);
  CHECK(chip.read(0x100) == 0x5A);
}

TEST_CASE("The 28F008SA erases a block, can be suspended and needs Vpp", "[i28f008sa]") {
  I28f008sa chip(kHz);
  const std::array<std::uint8_t, 1> image{0};
  chip.load(image, 0x30000);
  chip.write(0x30000, 0x20);
  chip.write(0x30000, 0xD0);
  CHECK(chip.read(0) == (I28f008sa::kReady | I28f008sa::kEraseError | I28f008sa::kVppLow));
  chip.write(0, 0x50);

  chip.set_vpp(true);
  chip.write(0x30000, 0x20);
  chip.write(0x30000, 0xD0);
  chip.advance(1'000'000);
  CHECK(chip.read(0) == 0);
  chip.write(0, 0xB0);
  CHECK(chip.read(0) == (I28f008sa::kReady | I28f008sa::kSuspended));
  chip.advance(5'000'000);
  chip.write(0, 0xFF);
  CHECK(chip.read(0x30000) == 0);
  chip.write(0, 0xD0);
  chip.advance(599'999);
  CHECK(chip.read(0) == 0);
  chip.advance(1);
  CHECK(chip.read(0) == I28f008sa::kReady);
  chip.write(0, 0xFF);
  CHECK(chip.read(0x30000) == 0xFF);
}

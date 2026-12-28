// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/nvram/i28f008sa/i28f008sa.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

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

TEST_CASE("The 28F008SA power-on keeps the array and resets command state", "[i28f008sa]") {
  I28f008sa chip(kHz);
  const std::array<std::uint8_t, 2> image{0x12, 0x34};
  chip.load(image, 0x20000);
  chip.write(0, 0x70);
  CHECK(chip.read(0) == I28f008sa::kReady);
  chip.write(0, 0x90);
  CHECK(chip.read(0) == I28f008sa::kManufacturer);

  chip.power_on();
  CHECK(chip.reads_array());
  CHECK(chip.read(0x20000) == 0x12);
  CHECK(chip.read(0x20001) == 0x34);
  chip.write(0, 0x70);
  CHECK(chip.read(0) == I28f008sa::kReady);
}

TEST_CASE("The 28F008SA marks a wrong erase confirmation and clear-status clears it", "[i28f008sa]") {
  I28f008sa chip(kHz);
  chip.set_vpp(true);
  chip.write(0x40000, 0x20);
  chip.write(0x40000, 0xD1);

  // The second confirmation must be D0; D1 sets both erase and program failure.
  CHECK(chip.read(0) == (I28f008sa::kReady | I28f008sa::kEraseError | I28f008sa::kProgramError));
  chip.write(0, 0x50);
  CHECK(chip.read(0) == I28f008sa::kReady);
  chip.write(0, 0xFF);
  CHECK(chip.read(0x40000) == 0xFF);
}

TEST_CASE("The 28F008SA reports low Vpp for a program and clears it with status", "[i28f008sa]") {
  I28f008sa chip(kHz);
  chip.write(0x500, 0x40);
  chip.write(0x500, 0xA5);

  CHECK(chip.read(0) == (I28f008sa::kReady | I28f008sa::kProgramError | I28f008sa::kVppLow));
  chip.write(0, 0x50);
  CHECK(chip.read(0) == I28f008sa::kReady);
  chip.write(0, 0xFF);
  CHECK(chip.read(0x500) == 0xFF);
}

TEST_CASE("The 28F008SA ignores erase-only commands while a program is busy", "[i28f008sa]") {
  I28f008sa chip(kHz);
  chip.set_vpp(true);
  chip.write(0x600, 0x40);
  chip.write(0x600, 0xA5);
  chip.write(0x700, 0xB0); // Suspend is valid only for an erase.
  chip.write(0x700, 0x20);
  chip.write(0x700, 0xD0);

  chip.advance(7);
  CHECK(chip.read(0) == 0);
  chip.advance(1);
  CHECK(chip.read(0) == I28f008sa::kReady);
  chip.write(0, 0xFF);
  CHECK(chip.read(0x600) == 0xA5);
  CHECK(chip.read(0x700) == 0xFF);
}

TEST_CASE("The 28F008SA erases the last block and stops at the end address", "[i28f008sa]") {
  I28f008sa chip(kHz);
  chip.set_vpp(true);
  chip.write(0xFFFFF, 0x40);
  chip.write(0xFFFFF, 0xA5);
  chip.advance(8);
  chip.write(0, 0xFF);
  CHECK(chip.read(0xFFFFF) == 0xA5);

  chip.write(0xFFFFF, 0x20);
  chip.write(0xFFFFF, 0xD0);
  chip.advance(1'599'999);
  CHECK(chip.read(0) == 0);
  chip.advance(1);
  CHECK(chip.read(0) == I28f008sa::kReady);
  chip.write(0, 0xFF);
  CHECK(chip.read(0xF0000) == 0xFF);
  CHECK(chip.read(0xFFFFF) == 0xFF);
}

TEST_CASE("The 28F008SA continues a saved program identically in a second chip", "[i28f008sa]") {
  I28f008sa first(kHz);
  first.set_vpp(true);
  first.write(0x800, 0x40);
  first.write(0x800, 0x3C);
  first.advance(4); // Four cycles of the eight-cycle program remain.
  CHECK(first.read(0) == 0);

  std::vector<std::byte> bytes;
  {
    auto writer = vitrine::emu::StateArchive::writer(bytes);
    first.sync_state(writer, "flash");
  }

  I28f008sa second(kHz);
  second.set_vpp(true);
  {
    auto reader = vitrine::emu::StateArchive::reader(bytes);
    second.sync_state(reader, "flash");
    reader.finish();
  }

  first.advance(4);
  second.advance(4);
  CHECK(first.read(0) == I28f008sa::kReady);
  CHECK(second.read(0) == first.read(0));
  first.write(0, 0xFF);
  second.write(0, 0xFF);
  CHECK(first.read(0x800) == 0x3C);
  CHECK(second.read(0x800) == first.read(0x800));
}

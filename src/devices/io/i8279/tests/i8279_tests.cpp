// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/i8279/i8279.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>

namespace vitrine::devices {
namespace {

constexpr int kDivider = 8;
constexpr std::int64_t kScan = 8 * 64 * kDivider;

struct Rig {
  I8279 chip;
  std::int64_t now = 0;
  std::array<std::uint8_t, I8279::kRows> rows{};

  explicit Rig(std::uint8_t mode) {
    chip.write_command(mode);
    chip.write_command(0x20 | kDivider);
    chip.run_to(now);
  }
  void hold(std::size_t row, std::uint8_t columns, bool shift = false, bool control = false) {
    rows[row] = columns;
    chip.set_keys(rows, shift, control);
  }
  void scans(int count) {
    now += count * kScan;
    chip.run_to(now);
  }
  [[nodiscard]] int waiting() const { return chip.read_status() & 7; }
};

} // namespace

TEST_CASE("8279: a key counts once it has settled, and once", "[i8279]") {
  Rig rig(0x00);
  rig.hold(3, 0x20);
  rig.scans(1);
  CHECK_FALSE(rig.chip.irq());
  rig.scans(2);
  CHECK(rig.chip.irq());
  CHECK(rig.waiting() == 1);
  rig.scans(20);
  CHECK(rig.waiting() == 1);
  rig.chip.write_command(0x40);
  CHECK(rig.chip.read_data() == ((3 << 3) | 5));
  CHECK_FALSE(rig.chip.irq());
  static_cast<void>(rig.chip.read_data());
  CHECK((rig.chip.read_status() & 0x10) != 0); // there was nothing left
}

TEST_CASE("8279: shift and control come with the key", "[i8279]") {
  Rig rig(0x00);
  rig.hold(1, 0x01, true, true);
  rig.scans(3);
  CHECK(rig.chip.read_data() == 0xC8);
}

TEST_CASE("8279: one key at a time leaves the second until the first is up", "[i8279]") {
  Rig rig(0x00);
  rig.hold(0, 0x01);
  rig.scans(4);
  rig.hold(2, 0x01);
  rig.scans(4);
  CHECK(rig.waiting() == 1);
  rig.hold(0, 0x00);
  rig.scans(4);
  CHECK(rig.waiting() == 2);
  CHECK(rig.chip.read_data() == 0x00);
  CHECK(rig.chip.read_data() == 0x10);
}

TEST_CASE("8279: many keys at once, up to eight waiting", "[i8279]") {
  Rig rig(0x02);
  rig.hold(0, 0xFF);
  rig.scans(3);
  CHECK((rig.chip.read_status() & 0x0F) == 0x08); // full
  CHECK((rig.chip.read_status() & 0x20) == 0);
  rig.hold(1, 0x01);
  rig.scans(3);
  CHECK((rig.chip.read_status() & 0x20) != 0); // one too many
  for (int key = 0; key < 8; ++key) {
    CHECK(rig.chip.read_data() == key);
  }
  rig.chip.write_command(0xC2);
  CHECK(rig.chip.read_status() == 0);
}

TEST_CASE("8279: a matrix of sensors", "[i8279]") {
  Rig rig(0x04);
  rig.scans(1);
  rig.hold(5, 0x81);
  rig.scans(2);
  CHECK(rig.chip.irq());
  CHECK((rig.chip.read_status() & 0x40) != 0);
  rig.chip.write_command(0x45);
  CHECK(rig.chip.read_data() == 0x81);
  CHECK_FALSE(rig.chip.irq());
}

TEST_CASE("8279: the display's memory", "[i8279]") {
  Rig rig(0x08);
  rig.chip.write_command(0xDC); // cleared to ones
  CHECK(rig.chip.display(15) == 0xFF);
  rig.chip.write_command(0x90); // from digit 0, going on by itself
  rig.chip.write_data(0x12);
  rig.chip.write_data(0x34);
  CHECK(rig.chip.display(0) == 0x12);
  CHECK(rig.chip.display(1) == 0x34);
  rig.chip.write_command(0x71);
  CHECK(rig.chip.read_data() == 0x34);
  rig.chip.write_command(0xA8); // the high half stays as it is
  rig.chip.write_command(0x80);
  rig.chip.write_data(0x99);
  CHECK(rig.chip.display(0) == 0x19);
  rig.chip.write_command(0xA1);
  CHECK(rig.chip.display(0) == 0x10);
}

} // namespace vitrine::devices

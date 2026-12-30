// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/optical/cdic/cdic.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <vector>

using vitrine::devices::Cdic;
using vitrine::devices::optical::CdImage;
using vitrine::devices::optical::kDataSectorBytes;

namespace {

constexpr std::uint16_t kAll = 0xFFFF;

CdImage numbered_disc() {
  constexpr std::size_t kSectors = 40;
  std::vector<std::uint8_t> data(kSectors * kDataSectorBytes);
  for (std::size_t at = 0; at < data.size(); ++at) {
    data[at] = static_cast<std::uint8_t>(at / kDataSectorBytes);
  }
  return CdImage::from_iso(std::move(data));
}

int ticks_until_interrupt(Cdic& chip) {
  int ticks = 0;
  while (!chip.interrupt() && ticks < 100) {
    chip.tick();
    ++ticks;
  }
  return ticks;
}

} // namespace

TEST_CASE("CDIC reads sectors into two places in turn", "[cdic]") {
  const CdImage disc = numbered_disc();
  Cdic chip;
  chip.set_disc(&disc);
  chip.write(0x3C00, 0x29, kAll);   // plain sectors
  chip.write(0x3C02, 0x0002, kAll); // from 00:02:05, the disc's sixth
  chip.write(0x3C04, 0x0500, kAll);
  chip.write(0x3FFE, 0xC000, kAll);
  CHECK(ticks_until_interrupt(chip) == 7);
  const std::uint32_t first = (chip.read(0x3FFE) & 1) * 0xA00U;
  CHECK(chip.ram_word(first) == 0x0002); // the sector's own time
  CHECK(chip.ram_word(first + 2) == 0x0501);
  CHECK(chip.ram_word(first + 4) == 0x0505);
  CHECK(chip.read(0x3FF6) == 0x8000);
  CHECK_FALSE(chip.interrupt());
  chip.tick();
  CHECK(chip.interrupt());
  const std::uint32_t second = (chip.read(0x3FFE) & 1) * 0xA00U;
  CHECK(second != first);
  CHECK(chip.ram_word(second + 4) == 0x0606);
}

TEST_CASE("CDIC stops when its data register says so", "[cdic]") {
  const CdImage disc = numbered_disc();
  Cdic chip;
  chip.set_disc(&disc);
  chip.write(0x3C00, 0x29, kAll);
  chip.write(0x3C02, 0x0002, kAll);
  chip.write(0x3FFE, 0xC000, kAll);
  ticks_until_interrupt(chip);
  chip.write(0x3FFE, 0, kAll);
  CHECK_FALSE(chip.interrupt());
  CHECK(ticks_until_interrupt(chip) == 100);
}

TEST_CASE("CDIC tells the disc's contents", "[cdic]") {
  const CdImage disc = numbered_disc();
  Cdic chip;
  chip.set_disc(&disc);
  chip.write(0x3C00, 0x27, kAll);
  chip.write(0x3FFE, 0xC000, kAll);
  ticks_until_interrupt(chip);
  const std::uint32_t at = (chip.read(0x3FFE) & 1) * 0xA00U + 0x924; // after the data: the subcode
  CHECK(chip.ram_word(at) == 0x41);
  CHECK(chip.ram_word(at + 4) == 0xA0);
}

TEST_CASE("CDIC plays out of its memory until a sector without a coding", "[cdic]") {
  Cdic chip;
  for (std::uint32_t at = 0; at < 0x3C00; at += 2) {
    chip.set_ram_word(at, 0);
  }
  for (const std::uint32_t place : {0x2800U, 0x3200U}) {
    chip.set_ram_word(place + 0x0A, 0x0001); // stereo, 37.8 kHz, four bits: four sectors' time
    for (std::uint32_t at = 0x0C; at < 0x90C; at += 2) {
      chip.set_ram_word(place + at, 0x1111);
    }
  }
  chip.write(0x3FFA, 0x2800, kAll);
  chip.tick();
  CHECK((chip.read(0x3FFA) & 0x0800) != 0);
  CHECK_FALSE(chip.interrupt());
  CHECK(chip.sound_rate() == 37'800);
  CHECK(chip.next_sample()[0] != 0);
  chip.set_ram_word(0x320A, 0x00FF); // the other place ends it
  CHECK(ticks_until_interrupt(chip) == 4);
  CHECK((chip.read(0x3FF4) & 0x8000) != 0);
  CHECK((chip.read(0x3FFA) & 0x0801) == 1);
}

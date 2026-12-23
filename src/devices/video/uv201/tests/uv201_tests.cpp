// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/uv201/uv201.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <vector>

namespace {

struct Host {
  int interrupts = 0;
  int blanks = 0;
  std::vector<std::uint16_t> reads;
  std::uint8_t video_read(std::uint16_t address) {
    reads.push_back(address);
    return 0xF0;
  }
  void video_interrupt() { ++interrupts; }
  void horizontal_blank(bool on) { blanks += on ? 1 : 0; }
};
using Chip = vitrine::devices::Uv201<Host>;

constexpr std::int64_t kFrame = std::int64_t{Chip::kLineDots} * Chip::kFrameLines;
constexpr std::int64_t kLine = Chip::kLineDots;

std::uint32_t dot(const Chip& chip, int x, int y) {
  return chip.pixels()[static_cast<std::size_t>(y * Chip::kWidth + x)];
}

} // namespace

TEST_CASE("UV201 draws an object", "[uv201]") {
  Host host;
  Chip chip(host);
  chip.power_on(0, 0);
  // object 0: column 0, at line 20, two bytes across, three lines high, at 48 on the line, red, from 0C10h
  chip.write(0x60, 20);
  chip.write(0x80, 0x00);
  chip.write(0x00, 0x10);
  chip.write(0x10, 0x8C);
  chip.write(0x20, 0x02);
  chip.write(0x30, 3);
  chip.write(0x40, 48);
  // the others are at line 511, out of the picture
  for (int object = 1; object < 16; ++object) {
    chip.write(0x60 + object, 0xFF);
    chip.write(0x80 + object, 0x80);
  }
  chip.write(0xF5, 0x04); // a blue background
  chip.write(0xF7, 0x04);
  chip.run_to(kLine * 40);

  CHECK(host.reads == std::vector<std::uint16_t>{0x0C10, 0x0C11, 0x0C12, 0x0C13, 0x0C14, 0x0C15});
  CHECK(chip.read(0x30) == 0);
  constexpr std::uint32_t kBlue = 0xFF0000AA;
  constexpr std::uint32_t kRed = 0xFFAA0000;
  constexpr int kLeft = 27 + 48;
  for (int y = 20; y < 23; ++y) {
    CHECK(dot(chip, kLeft - 1, y) == kBlue);
    CHECK(dot(chip, kLeft, y) == kRed);
    CHECK(dot(chip, kLeft + 3, y) == kRed);
    CHECK(dot(chip, kLeft + 4, y) == kBlue);
    CHECK(dot(chip, kLeft + 8, y) == kRed);
  }
  CHECK(dot(chip, kLeft, 19) == kBlue);
  CHECK(dot(chip, kLeft, 23) == kBlue);
}

TEST_CASE("UV201 interrupt and the beam's place", "[uv201]") {
  Host host;
  Chip chip(host);
  chip.power_on(0, 0);
  chip.write(0xF0, 4);
  chip.write(0xF7, 0x88); // line 260
  chip.run_to(kFrame);
  CHECK(host.interrupts == 2);
  CHECK(host.blanks == Chip::kFrameLines);
  CHECK(chip.read(0xF9) == 4);
  CHECK((chip.read(0xFA) & 1) == 1);

  chip.write(0xF7, 0x0A); // freeze
  chip.run_to(kFrame + kLine * 7 + 100);
  chip.set_external(false);
  CHECK(chip.read(0xF8) == 100);
  CHECK(chip.read(0xF9) == 7);
  CHECK(chip.read(0xFB) == 7);
  CHECK((chip.read(0xFA) & 0x81) == 0x80);
  CHECK(host.interrupts == 2);
}

TEST_CASE("UV201 bus requests", "[uv201]") {
  Host host;
  Chip chip(host);
  chip.power_on(0, 0);
  CHECK(chip.request_bus(false) == 4);
  CHECK(chip.request_bus(true) == 6);
  chip.run_to(2);
  CHECK(chip.request_bus(true) == 8);
}

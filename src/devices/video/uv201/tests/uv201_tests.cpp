// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/uv201/uv201.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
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
  constexpr int kLeft = 48;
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

TEST_CASE("UV201 power-on clears memory but reset keeps the registers", "[uv201]") {
  Host host;
  Chip chip(host);
  chip.power_on(0, 0);
  chip.write(0x00, 0xA5);
  chip.write(0xF0, 0x9C);
  chip.write(0xF2, 0x17);
  chip.write(0xF5, 0x04);
  chip.write(0xF7, 0x8E);

  chip.reset();
  CHECK(chip.read(0x00) == 0xA5); // reset does not write the chip's RAM or register map
  CHECK(chip.read(0xF8) == 0);
  CHECK(chip.read(0xF9) == 0);
  CHECK(chip.request_bus(false) == 4);

  chip.power_on(0, 0);
  CHECK(chip.read(0x00) == 0); // power-on clears all 144 bytes of RAM
}

TEST_CASE("UV201 a height of one leaves range after the object's first line", "[uv201]") {
  Host host;
  Chip chip(host);
  chip.power_on(0, 0);
  chip.write(0x60, 20);
  chip.write(0x80, 0x00);
  chip.write(0x00, 0x10);
  chip.write(0x10, 0x80);
  chip.write(0x20, 0x01);
  chip.write(0x30, 1);
  chip.write(0x40, 48);
  for (int object = 1; object < 16; ++object) {
    chip.write(0x60 + object, 0xFF);
    chip.write(0x80 + object, 0x80);
  }
  chip.write(0xF7, 0x04);
  chip.run_to(kLine * 21);

  CHECK(chip.read(0x30) == 0);            // height 1 decrements modulo 64 to 0 after drawing
  CHECK(dot(chip, 48, 20) == 0xFFAA0000); // line 20 is the first and only drawn line
  CHECK(dot(chip, 48, 21) == 0xFF000000); // the object has no vertical range by line 21
}

TEST_CASE("UV201 a state round trip resumes fetching and drawing alike", "[uv201]") {
  Host host_a;
  Host host_b;
  Chip a(host_a);
  Chip b(host_b);
  a.power_on(0, 0);
  b.power_on(0, 0);

  a.write(0x60, 20);
  a.write(0x80, 0x00);
  a.write(0x00, 0x10);
  a.write(0x10, 0x8C);
  a.write(0x20, 0x02);
  a.write(0x30, 3);
  a.write(0x40, 48);
  b.write(0x60, 20);
  b.write(0x80, 0x00);
  b.write(0x00, 0x10);
  b.write(0x10, 0x8C);
  b.write(0x20, 0x02);
  b.write(0x30, 3);
  b.write(0x40, 48);
  for (int object = 1; object < 16; ++object) {
    a.write(static_cast<int>(0x60 + object), 0xFF);
    a.write(static_cast<int>(0x80 + object), 0x80);
    b.write(static_cast<int>(0x60 + object), 0xFF);
    b.write(static_cast<int>(0x80 + object), 0x80);
  }
  a.write(0xF5, 0x04);
  b.write(0xF5, 0x04);
  a.write(0xF7, 0x04);
  b.write(0xF7, 0x04);

  a.run_to(kLine * 20);
  b.run_to(kLine * 20);
  std::vector<std::byte> state;
  auto writer = vitrine::emu::StateArchive::writer(state);
  a.sync_state(writer);
  auto reader = vitrine::emu::StateArchive::reader(state);
  b.sync_state(reader);
  reader.finish();

  a.run_to(kLine * 40);
  b.run_to(kLine * 40);
  CHECK(host_a.reads == host_b.reads);
  CHECK(std::equal(a.pixels(), a.pixels() + static_cast<std::size_t>(Chip::kWidth) * Chip::kHeight, b.pixels()));
}

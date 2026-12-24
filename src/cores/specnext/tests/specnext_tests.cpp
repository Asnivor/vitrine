// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/shared/tests/test_machine.h"
#include "cores/specnext/copper.h"
#include "cores/specnext/memory.h"
#include "cores/specnext/sprites.h"
#include "cores/specnext/video.h"
#include "devices/storage/snapshot/nex/nex.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

namespace vitrine {
namespace {

using cores::specnext::Copper;
using cores::specnext::Memory;
using cores::specnext::Palette;
using cores::specnext::Sprites;
using cores::specnext::Video;
using cores::testing::TestMachine;

constexpr std::size_t kHeader = 512;
constexpr std::size_t kBank = 0x4000;

// A .nex program of one bank, number 2, which is at &8000 and starts there.
std::vector<std::uint8_t> program(std::initializer_list<std::uint8_t> code) {
  std::vector<std::uint8_t> image(kHeader + kBank);
  const std::string mark = "NextV1.2";
  std::copy(mark.begin(), mark.end(), image.begin());
  image[9] = 1;     // bank
  image[11] = 4;    // border
  image[12] = 0xFE; // SP = &BFFE
  image[13] = 0xBF;
  image[15] = 0x80; // PC = &8000
  image[18 + 2] = 1;
  image[139] = 3; // at &C000
  std::copy(code.begin(), code.end(), image.begin() + kHeader);
  return image;
}

// Runs a program that ends by going round for ever.
TestMachine start(std::initializer_list<std::uint8_t> code) {
  TestMachine machine("specnext", "next");
  machine.insert("program", program(code), "test.nex");
  machine.run(60);
  return machine;
}

} // namespace

TEST_CASE("The Next's memory: pages, the paging ports and Layer 2's windows", "[specnext]") {
  Memory memory;
  memory.power_on();
  memory.write(0xC000, 0x11);
  CHECK(memory.ram()[0] == 0x11);
  CHECK(memory.page(2) == 0x0A);

  memory.set_page(6, 0x0A); // the screen's page a second time
  memory.write(0xC123, 0x22);
  CHECK(memory.read(0x4123) == 0x22);
  CHECK(memory.shows(0xC123));

  memory.write_7ffd(7);
  CHECK(memory.page(6) == 14);
  memory.write_dffd(2); // bank 16 more than the port's
  CHECK(memory.page(6) == 46);
  memory.write_7ffd(0x20);
  CHECK(memory.locked());
  memory.write_7ffd(3);
  CHECK(memory.page(6) == 32);
  memory.unlock();
  CHECK_FALSE(memory.locked());

  memory.set_page(7, 0xFE); // no page: nothing there
  memory.write(0xE000, 0x33);
  CHECK(memory.read(0xE000) == 0xFF);

  memory.write_123b(0x01); // writes to the lowest 16K go to bank 8
  memory.write(0x0000, 0x44);
  CHECK(memory.ram()[8 * kBank] == 0x44);
}

TEST_CASE("The Next's copper waits for the beam and writes registers", "[specnext]") {
  Copper copper;
  std::size_t at = 0;
  for (const int value : {0x40, 0x07, 0x80, 0x10, 0x41, 0x55, 0xFF, 0xFF}) { // MOVE, WAIT line 16, MOVE, WAIT for ever
    copper.write_list(at++, static_cast<std::uint8_t>(value));
  }
  std::vector<std::pair<int, std::int64_t>> moves;
  const auto wait = [](int line, int /*column*/, std::int64_t now) {
    return line >= 312 ? Copper::kNever : std::max<std::int64_t>(now, line * 100);
  };
  const auto move = [&](std::uint8_t number, std::uint8_t /*value*/, std::int64_t when) {
    moves.emplace_back(number, when);
  };
  copper.set_mode(Copper::kFromStart, 10);
  copper.run_to(1000, wait, move);
  REQUIRE(moves.size() == 1);
  CHECK(copper.due() == 1600);
  copper.run_to(5000, wait, move);
  REQUIRE(moves.size() == 2);
  CHECK(moves[0] == std::pair<int, std::int64_t>(0x40, 10));
  CHECK(moves[1].first == 0x41);
  CHECK(moves[1].second >= 1600);
  CHECK(copper.due() == Copper::kNever);
}

TEST_CASE("The Next's sprites: size, a sprite beside its anchor, and two that touch", "[specnext]") {
  constexpr std::uint8_t kTransparent = 0xE3;
  Sprites sprites;
  sprites.reset();
  sprites.select(0);
  for (int pixel = 0; pixel < 256; ++pixel) {
    sprites.write_pattern(pixel % 16 == 15 ? kTransparent : 0x42);
  }
  for (const int value : {40, 50, 0, 0xC0, 0x08,    // twice as wide, a composite anchor
                          60, 1, 0, 0xC0, 0x40}) {  // 60 to the right, one line down
    sprites.write_attribute(static_cast<std::uint8_t>(value));
  }
  Sprites::Line line{};
  sprites.draw_line(50, kTransparent, false, line);
  CHECK(line[39] == 0);
  CHECK(line[40] == (Sprites::kOpaque | 0x42));
  CHECK(line[69] == (Sprites::kOpaque | 0x42));
  CHECK(line[70] == 0);
  CHECK(line[100] == 0);
  sprites.draw_line(51, kTransparent, false, line);
  CHECK(line[100] == (Sprites::kOpaque | 0x42));
  CHECK(sprites.read_status() == 0);

  sprites.write_mirror_sprite(2);
  int attribute = 0;
  for (const int value : {45, 50, 0, 0x80}) {
    sprites.write_mirror_attribute(attribute++, static_cast<std::uint8_t>(value), false);
  }
  sprites.draw_line(50, kTransparent, false, line);
  CHECK(sprites.read_status() == 1);
  CHECK(sprites.read_status() == 0);
}

TEST_CASE("The Next's Layer 2 is in front of the ULA, in its window", "[specnext]") {
  cores::specnext::Registers registers{};
  registers[0x12] = 8;
  registers[0x14] = 0xE3;
  std::vector<std::uint8_t> memory(Memory::kSize);
  constexpr std::size_t kLayer2 = 0x40000 + 8 * kBank;
  std::fill_n(memory.begin() + kLayer2, 256 * 192, std::uint8_t{0x1C});
  memory[kLayer2 + 3] = 0xE3; // transparent
  Video video(registers, memory);
  video.reset();
  video.palette().set(Palette::kLayer2, 0x1C, Palette::widen(0x1C));
  video.palette().set(Palette::kLayer2, 0xE3, Palette::widen(0xE3));
  video.palette().set(Palette::kUla, 0x10, Palette::widen(0xE0));
  video.set_layer2(true);
  for (const int edge : {0, 99, 0, 191}) {
    video.write_clip(0, static_cast<std::uint8_t>(edge));
  }
  const auto timing = cores::specnext::timing_for(cores::specnext::kTimingPlus3, false);
  video.begin_frame(timing);
  video.end_frame();

  const auto view = video.view();
  constexpr std::uint32_t kGreen = 0xFF00FF00;
  constexpr std::uint32_t kRed = 0xFFFF0000;
  const std::size_t first = static_cast<std::size_t>(48) * Video::kWidth + 96; // of the ULA's pixels
  CHECK(view.pixels[first - 1] == kRed);
  CHECK(view.pixels[first] == kGreen);
  CHECK(view.pixels[first + 6] == kRed);
  CHECK(view.pixels[first + 199] == kGreen);
  CHECK(view.pixels[first + 200] == kRed);
}

TEST_CASE("The parts of a .nex program", "[specnext][nex]") {
  auto image = program({0x18, 0xFE});
  image[18 + 5] = 1; // bank 5, which comes first
  image.insert(image.begin() + kHeader, kBank, std::uint8_t{0x77});
  image.insert(image.end(), 10, std::uint8_t{0});
  REQUIRE(devices::is_nex(image));
  const auto nex = devices::read_nex(image);
  CHECK(nex.version == "V1.2");
  CHECK(nex.program_counter == 0x8000);
  CHECK(nex.stack_pointer == 0xBFFE);
  CHECK(nex.border == 4);
  CHECK(nex.entry_bank == 3);
  REQUIRE(nex.blocks.size() == 2);
  CHECK(nex.blocks[0].bank == 5);
  CHECK(nex.blocks[0].data[0] == 0x77);
  CHECK(nex.blocks[1].bank == 2);
  CHECK(nex.blocks[1].data[0] == 0x18);
  CHECK(nex.appended == 10);

  image.resize(kHeader);
  CHECK_THROWS(devices::read_nex(image));
}

TEST_CASE("The Next without a program shows the 48K's BASIC", "[specnext]") {
  TestMachine machine("specnext", "next");
  machine.run(150);
  CHECK(machine.lit_pixels() > 100);
  CHECK(machine.peek(0x5C3A) == 0xFF); // BASIC's variables: no error
}

TEST_CASE("The Next starts a .nex program, which may use the Z80N and the registers", "[specnext]") {
  auto machine = start({
      0x11, 0x0D, 0x0C,       // LD DE,&0C0D
      0xED, 0x30,             // MUL D,E
      0x7B,                   // LD A,E
      0x32, 0x00, 0x90,       // LD (&9000),A
      0xED, 0x91, 0x56, 0x04, // NEXTREG &56,4: &8000's page at &C000 too
      0x3E, 0x5A,             // LD A,&5A
      0x32, 0x01, 0xD0,       // LD (&D001),A
      0x01, 0x3B, 0x24,       // LD BC,&243B
      0x3E, 0x07,             // LD A,7
      0xED, 0x79,             // OUT (C),A
      0x04,                   // INC B
      0xED, 0x78,             // IN A,(C)
      0x32, 0x02, 0x90,       // LD (&9002),A
      0x18, 0xFE,             // JR $
  });
  CHECK(machine.peek(0x9000) == 156);
  CHECK(machine.peek(0x9001) == 0x5A);
  CHECK(machine.peek(0x9002) == 0x33); // 28 MHz
}

TEST_CASE("The Next's own interrupt vectors", "[specnext]") {
  auto machine = start({
      0xF3,                   // DI
      0x3E, 0x81,             // LD A,&81
      0xED, 0x47,             // LD I,A
      0xED, 0x5E,             // IM 2
      0xED, 0x91, 0xC0, 0x41, // NEXTREG &C0,&41: vectors from &40
      0x21, 0x20, 0x80,       // LD HL,&8020
      0x22, 0x56, 0x81,       // LD (&8156),HL: the ULA's, 11
      0xFB,                   // EI
      0x18, 0xFE,             // JR $
      0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
      0x21, 0x00, 0x90,       // &8020: LD HL,&9000
      0x34,                   // INC (HL)
      0xFB,                   // EI
      0xED, 0x4D,             // RETI
  });
  const int before = machine.peek(0x9000);
  CHECK(before > 5);
  machine.run(10);
  CHECK(machine.peek(0x9000) == before + 10);
}

TEST_CASE("The Next's controls each have a use", "[specnext]") {
  TestMachine machine("specnext", "next");
  cores::testing::check_controls(machine);
}

TEST_CASE("The Next: a replay and a state halfway", "[specnext]") {
  TestMachine machine("specnext", "next");
  cores::testing::check_replay(machine, 400, [](int frame) -> std::vector<std::string> {
    if (frame % 40 < 4 && frame > 200) {
      return {"Key P"};
    }
    return {};
  });
}

} // namespace vitrine

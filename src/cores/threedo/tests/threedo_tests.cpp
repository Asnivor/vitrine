// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The 3DO's chips on their own, and the machine with its own ROMs and discs (local). Its test ROM is in
// tests/roms/threedo.

#include "cores/shared/tests/test_machine.h"
#include "cores/threedo/cel_engine.h"
#include "cores/threedo/clio.h"
#include "cores/threedo/controllers.h"
#include "cores/threedo/display.h"
#include "cores/threedo/madam.h"
#include "cores/threedo/memory.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

using namespace vitrine;
using cores::testing::TestMachine;
using cores::threedo::CelEngine;
using cores::threedo::Display;
using cores::threedo::Madam;
using cores::threedo::Memory;

namespace {

const std::filesystem::path kDiscs = cores::testing::kLocalData / "consoles/3do";

constexpr std::uint32_t kScreen = 0x200000;
constexpr std::uint32_t kBlock = 0x1000;
constexpr std::uint32_t kPicture = 0x2000;

// A frame buffer of 320 by 240 and a control block that draws a picture of `rows` by `width` at 10, 20, as it is.
struct Bench {
  Memory memory;
  CelEngine cels;
  std::uint32_t flags = 0x7F660010; // everything loaded but the palette, both directions, black stays black
  std::uint32_t mixer = 0x1F001F00; // the picture, once
  std::uint32_t dx = 1U << 20;
  std::uint32_t down = 1U << 16;

  Bench() {
    cels.control = 0xE1500000;
    cels.pitches = 0x1414;
    cels.clip = 239U << 16 | 319;
    cels.read_base = cels.write_base = kScreen;
  }
  void draw(std::uint32_t first, std::uint32_t second) {
    std::uint32_t at = kBlock;
    for (const std::uint32_t word :
         {flags, 0U, kPicture, 0x3000U, 10U << 16, 20U << 16, dx, 0U, 0U, down, 0U, 0U, mixer, first, second}) {
      memory.write(at, word);
      at += 4;
    }
    cels.start(kBlock);
    cels.run_cel(memory);
    CHECK_FALSE(cels.running());
  }
  [[nodiscard]] int pixel(unsigned x, unsigned y) const {
    return memory.read_half(kScreen + (y / 2 * 320 + x) * 4 + y % 2 * 2);
  }
  void put(unsigned x, unsigned y, int value) {
    memory.write_half(kScreen + (y / 2 * 320 + x) * 4 + y % 2 * 2, static_cast<std::uint16_t>(value));
  }
};

constexpr std::uint32_t kFour16Bit = 1U << 6 | 0x16; // two rows of 16 bits, colours as they are
constexpr std::uint32_t kFourWide = 0x1003;          // two words a row, blue's lowest bit kept

std::vector<int> covered(const CelEngine::Corners& corners) {
  std::vector<int> spans;
  CelEngine::fill(corners, 0, 100, [&](const CelEngine::Span& span) {
    spans.insert(spans.end(), {span.y, span.left, span.right, span.clockwise ? 1 : 0});
    return true;
  });
  return spans;
}

} // namespace

TEST_CASE("3DO: a cel's pixel covers what is between its corners", "[threedo]") {
  CHECK(covered({{{5, 5}, {6, 5}, {6, 6}, {5, 6}}}) == std::vector<int>{5, 5, 6, 1});
  CHECK(covered({{{5, 5}, {4, 5}, {4, 6}, {5, 6}}}) == std::vector<int>{5, 4, 5, 0}); // turned over
  CHECK(covered({{{5, 5}, {5, 5}, {5, 6}, {5, 6}}}).empty());
  // On its point: rows from the top to above the bottom.
  CHECK(covered({{{4, 0}, {8, 4}, {4, 8}, {0, 4}}}) ==
        std::vector<int>{1, 3, 5, 1, 2, 2, 6, 1, 3, 1, 7, 1, 4, 0, 8, 1, 5, 1, 7, 1, 6, 2, 6, 1, 7, 3, 5, 1});
}

TEST_CASE("3DO: a picture of 16 bits is drawn and black is left out", "[threedo]") {
  Bench bench;
  bench.memory.write(kPicture, 0x12340000);
  bench.memory.write(kPicture + 4, 0x7FFF0421);
  bench.memory.write(kPicture + 8, 0x00010002);
  bench.memory.write(kPicture + 12, 0x7C0003E0);
  bench.put(11, 20, 0x5555);
  bench.draw(kFour16Bit, kFourWide);
  CHECK(bench.pixel(10, 20) == 0x1234);
  CHECK(bench.pixel(11, 20) == 0x5555);
  CHECK(bench.pixel(12, 20) == 0x7FFF);
  CHECK(bench.pixel(13, 20) == 0x0421);
  CHECK(bench.pixel(10, 21) == 0x0001);
  CHECK(bench.pixel(13, 21) == 0x03E0);
  CHECK(bench.pixel(14, 20) == 0);
}

TEST_CASE("3DO: a picture is stretched, and mixed with what is there", "[threedo]") {
  Bench bench;
  bench.memory.write(kPicture, 0x7FFF7C00);
  bench.memory.write(kPicture + 4, 0x7FFF7FFF);
  bench.memory.write(kPicture + 8, 0x7FFF7FFF);
  bench.memory.write(kPicture + 12, 0x7FFF7FFF);
  bench.dx = 3U << 20;
  bench.down = 2U << 16;
  bench.mixer = 0x1F811F81; // the two of them, halved
  bench.put(10, 20, 0x001F);
  bench.draw(kFour16Bit, kFourWide);
  CHECK(bench.pixel(10, 20) == (15 << 10 | 15 << 5 | 31));
  CHECK(bench.pixel(12, 21) == (15 << 10 | 15 << 5 | 15));
  CHECK(bench.pixel(13, 20) == 15 << 10);
  CHECK(bench.pixel(21, 23) == (15 << 10 | 15 << 5 | 15));
  CHECK(bench.pixel(22, 23) == 0);
  CHECK(bench.pixel(21, 24) == 0);
}

TEST_CASE("3DO: the pixel processor subtracts and limits", "[threedo]") {
  Bench bench;
  bench.memory.write(kPicture, 0x294A294A); // 10, 10, 10
  bench.memory.write(kPicture + 4, 0x294A294A);
  bench.flags |= 0x400;     // AV
  bench.mixer = 0x1F821F82; // what is there taken from it
  bench.put(10, 20, 4 << 10 | 12 << 5 | 10);
  bench.draw(0x16, kFourWide);
  CHECK(bench.pixel(10, 20) == 6 << 10);
  CHECK(bench.pixel(11, 20) == 0x294A);
}

TEST_CASE("3DO: packed pictures have runs, gaps and early ends", "[threedo]") {
  Bench bench;
  for (std::uint32_t i = 0; i < 16; ++i)
    bench.memory.write_half(0x3000 + 2 * i, static_cast<std::uint16_t>(0x100 + i));
  bench.flags |= 0x00800200;                    // with the palette, packed
  bench.memory.write(kPicture, 0x00411282);     // two pixels, three clear ones
  bench.memory.write(kPicture + 4, 0xC3500000); // four of one colour, the end
  bench.memory.write(kPicture + 8, 0x00C09000);
  bench.memory.write(kPicture + 12, 0);
  bench.draw(1U << 6 | 3, 0);
  CHECK(bench.pixel(10, 20) == 0x101);
  CHECK(bench.pixel(11, 20) == 0x102);
  CHECK(bench.pixel(12, 20) == 0);
  CHECK(bench.pixel(14, 20) == 0);
  CHECK(bench.pixel(15, 20) == 0x105);
  CHECK(bench.pixel(18, 20) == 0x105);
  CHECK(bench.pixel(19, 20) == 0);
  CHECK(bench.pixel(10, 21) == 0x109);
  CHECK(bench.pixel(11, 21) == 0);
}

TEST_CASE("3DO: the dots between pixels are mixed by distance", "[threedo]") {
  // Bits 7 and 6 the pixel's own half, down and right; then the one beside it, the one below, the one across.
  CHECK(Display::weigh(0b10'00'00'00) == Display::Weights{4, 0, 0, 0}); // its colour is right here
  CHECK(Display::weigh(0b00'00'00'00) == Display::Weights{2, 0, 2, 0});
  CHECK(Display::weigh(0b11'11'11'11) == Display::Weights{2, 2, 0, 0});
  CHECK(Display::weigh(0b01'01'01'01) == Display::Weights{1, 1, 1, 1});
}

TEST_CASE("3DO: a matrix by a vector, and brought nearer", "[threedo]") {
  Madam madam;
  madam.power_on();
  const auto set = [&](unsigned number, std::int32_t value) {
    madam.write(0x600 + 4 * number, static_cast<std::uint32_t>(value), 0xFFFFFFFF);
  };
  const auto get = [&](unsigned number) { return static_cast<std::int32_t>(madam.read(0x600 + 4 * number)); };
  constexpr std::int32_t kOne = 0x10000;
  for (unsigned i = 0; i < 3; ++i) {
    set(5 * i, kOne);
  }
  set(16, 6 * kOne);
  set(17, -4 * kOne);
  set(18, 2 * kOne);
  set(32, 1); // 1.0 of 32.32: with a depth of 2, a half
  set(33, 0);
  madam.write(0x7FC, 2, 0xFFFFFFFF);
  CHECK(get(28) == 6 * kOne);
  CHECK(get(29) == -4 * kOne);
  madam.write(0x7FC, 3, 0xFFFFFFFF);
  CHECK(get(24) == 6 * kOne); // the last result has gone up
  CHECK(get(28) == 0);        // 1.0 / 2.0 in whole numbers
  set(32, kOne);
  madam.write(0x7FC, 3, 0xFFFFFFFF);
  CHECK(get(28) == 3 * kOne);
  CHECK(get(29) == -2 * kOne);
  CHECK(get(30) == 2 * kOne);
}

TEST_CASE("3DO: a timer counts the one before it", "[threedo]") {
  cores::threedo::Clio clio;
  clio.power_on();
  constexpr std::uint32_t kAll = 0xFFFFFFFF;
  clio.write(0x100, 1, kAll); // timer 0: every second tick
  clio.write(0x104, 1, kAll);
  clio.write(0x108, 1, kAll); // timer 1: every second of those
  clio.write(0x10C, 1, kAll);
  clio.write(0x200, 0x73, kAll);
  clio.write(0x48, 1U << 10, kAll);
  std::vector<int> interrupts;
  for (int tick = 1; tick <= 8; ++tick) {
    clio.tick_timers();
    if (clio.interrupting()) {
      interrupts.push_back(tick);
      clio.write(0x44, kAll, kAll);
    }
  }
  CHECK(interrupts == std::vector<int>{4, 8});
}

TEST_CASE("3DO: what each controller sends", "[threedo]") {
  using cores::threedo::Hand;
  using Bytes = std::vector<std::uint8_t>;
  emu::ControllerDefinition definition{"test"};
  Hand pad(definition, 1, Hand::Kind::Pad);
  Hand mouse(definition, 2, Hand::Kind::Mouse);
  Hand gun(definition, 3, Hand::Kind::Gun);
  Hand stick(definition, 4, Hand::Kind::Stick);
  const auto sent = [&](Hand& hand, std::vector<std::pair<const char*, int>> places, std::vector<const char*> buttons,
                        bool was_read = true) {
    emu::InputFrame input(definition);
    for (const auto& [name, place] : places) {
      input.set_axis(*definition.find_axis(name), place);
    }
    for (const char* name : buttons) {
      input.set_pressed(*definition.find_button(name), true);
    }
    hand.sample(input, was_read);
    Bytes bytes;
    hand.send(bytes);
    return bytes;
  };
  CHECK(sent(pad, {}, {"P1 Down", "P1 A", "P1 L"}) == Bytes{0x91, 0x04});
  // down first, then to the right; what hasn't been read is added to
  CHECK(sent(mouse, {{"P2 Mouse X", 3}, {"P2 Mouse Y", -1}}, {"P2 Mouse Left"}) == Bytes{0x49, 0x8F, 0xFC, 0x03});
  CHECK(sent(mouse, {{"P2 Mouse X", 2}}, {}, false) == Bytes{0x49, 0x0F, 0xFC, 0x05});
  CHECK(sent(mouse, {}, {}) == Bytes{0x49, 0, 0, 0});
  // The system's example turns the gun's count into a place.
  const auto place = [](const Bytes& bytes) {
    const int count = ((bytes[1] << 19 | bytes[2] << 11 | bytes[3] << 3 | bytes[4] >> 5) & 0xFFFFF) - 12835;
    return std::pair(10 * count % 12707 * 320 / 10300, 10 * count / 12707);
  };
  const auto corner = sent(gun, {{"P3 Gun X", 0}, {"P3 Gun Y", 0}}, {"P3 Gun Trigger"});
  CHECK(corner[0] == 0x4D);
  CHECK((corner[1] & 0xF8) == 0x80);
  CHECK(place(corner) == std::pair(0, 0));
  CHECK(place(sent(gun, {{"P3 Gun X", 1023}, {"P3 Gun Y", 1023}}, {})) == std::pair(319, 239));
  CHECK(sent(gun, {}, {"P3 Gun Offscreen"}) == Bytes{0x4D, 0x80, 0, 0, 0}); // the trigger, and no light
  CHECK(sent(stick, {{"P4 Stick X", 1023}, {"P4 Stick Y", 0}, {"P4 Throttle", 512}}, {"P4 Trigger", "P4 R"}) ==
        Bytes{0x01, 0x7B, 0x08, 0xFF, 0xC0, 0x08, 0x02, 0x80, 0x10});
}

TEST_CASE("3DO: discs start", "[threedo]") {
  for (const char* disc :
       {"Doom (USA).chd", "Icebreaker (USA).chd", "Slam 'N Jam '95 (USA, Europe).chd", "Wolfenstein 3D (USA).chd"}) {
    DYNAMIC_SECTION(disc) {
      TestMachine machine("threedo", "");
      machine.insert_file("cdrom", kDiscs / disc);
      machine.run(1500); // the machine's own animation, which ends in its name standing still, is over by then
      auto lit = machine.lit_pixels();
      int pictures = 0;
      for (int i = 0; i < 8; ++i) {
        const auto before = machine.picture();
        machine.press({"P1 A"}, 10);
        machine.run(290);
        lit = std::max(lit, machine.lit_pixels());
        pictures += machine.rows_changed(before) > 60 ? 1 : 0;
      }
      CHECK(lit > 20'000);
      CHECK(pictures >= 3);
    }
  }
}

// It loops for ever where the console's memory has no file system.
TEST_CASE("3DO: a game that needs the saved games' memory to be formatted", "[threedo]") {
  TestMachine machine("threedo", "", {{"player2", std::string("Gun")}});
  CHECK(machine.session().save_ram().value().empty()); // nothing of the user's in it yet
  machine.insert_file("cdrom", kDiscs / "Mad Dog McCree (US).chd");
  CHECK(machine.run_until([&] { return machine.lit_pixels() > 100'000; }, 1600));
}

TEST_CASE("3DO: the same after going back to a state", "[threedo][determinism]") {
  TestMachine machine("threedo", "");
  machine.insert_file("cdrom", kDiscs / "Icebreaker (USA).chd");
  cores::testing::check_replay(machine, 1600, [](int frame) {
    return frame % 200 < 10 ? std::vector<std::string>{"P1 A"} : std::vector<std::string>{};
  });
}

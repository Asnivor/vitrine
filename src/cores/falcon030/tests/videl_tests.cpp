// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/falcon030/videl.h"

#include "cores/atari030/clocks.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <vector>

namespace vitrine::cores::falcon030 {
namespace {
// TOS's values for a mode (EmuTOS bios/videl.c): HHT to HSS, then VFT to VSS.
struct Mode {
  std::array<int, 6> horizontal;
  std::array<int, 6> vertical;
  int width;   // FF8210
  int mode;    // FF82C2
  int control; // FF82C0
};
constexpr std::array<int, 6> kVga480 = {0x419, 0x3ff, 0x3f, 0x3f, 0x3ff, 0x415};
constexpr std::array<int, 6> kVga400 = {0x419, 0x3af, 0x8f, 0x8f, 0x3af, 0x415};
constexpr std::array<int, 6> kPal = {0x271, 0x265, 0x2f, 0x7f, 0x20f, 0x26b};
constexpr std::array<int, 6> kPalInterlaced = {0x270, 0x265, 0x2f, 0x7e, 0x20e, 0x26b};

constexpr Mode kVga16 = {{0xc6, 0x8d, 0x15, 0x2a3, 0x7c, 0x96}, kVga480, 0xa0, 8, 0x186};
constexpr Mode kVgaTrue = {{0xc6, 0x8d, 0x15, 0x2ac, 0x91, 0x96}, kVga480, 0x140, 5, 0x186};
constexpr Mode kVgaStLow = {{0x17, 0x12, 0x01, 0x20e, 0x0d, 0x11}, kVga400, 0x50, 5, 0x186};
constexpr Mode kPal16 = {{0x1fe, 0x199, 0x50, 0x4d, 0xfe, 0x1b2}, kPal, 0xa0, 4, 0x181};
constexpr Mode kPalWoven = {{0x1fe, 0x199, 0x50, 0x4d, 0xfe, 0x1b2}, kPalInterlaced, 0xa0, 6, 0x181};
constexpr Mode kPalTrue = {{0xfe, 0xcb, 0x27, 0x2e, 0x8f, 0xd8}, kPal, 0x140, 0, 0x181};

struct Bench {
  Videl videl;
  std::vector<std::uint8_t> ram = std::vector<std::uint8_t>(1024 * 1024);
  std::int64_t now = 0;
  std::int64_t length = 0;
  int pulses = 0;

  explicit Bench(Monitor monitor) : videl(monitor) { videl.reset(0); }

  void word(int offset, int value) {
    videl.write(offset, static_cast<std::uint8_t>(value >> 8));
    videl.write(offset + 1, static_cast<std::uint8_t>(value));
  }
  void colour(int index, std::uint32_t value) {
    for (int i = 0; i < 4; ++i) {
      videl.write_palette(index * 4 + i, static_cast<std::uint8_t>(value >> (3 - i) * 8));
    }
  }
  void set(const Mode& mode, int shift) {
    for (int i = 0; i < 6; ++i) {
      word(0x82 + i * 2, mode.horizontal[static_cast<std::size_t>(i)]);
      word(0xa2 + i * 2, mode.vertical[static_cast<std::size_t>(i)]);
    }
    if (shift >= 0) {
      word(0x66, shift);
    } else {
      videl.write(0x60, 0);
    }
    word(0x10, mode.width);
    word(0xc2, mode.mode);
    word(0xc0, mode.control);
    fields(3);
  }
  void fields(int count) {
    for (int i = 0; i < count; ++i) {
      pulses = 0;
      const auto start = now;
      for (bool done = false; !done;) {
        now = videl.next_event();
        const auto events = videl.step(ram);
        pulses += events.display && videl.display() ? 1 : 0;
        done = events.field;
      }
      length = now - start;
    }
  }
  [[nodiscard]] std::uint32_t pixel(int x, int y) const {
    return videl.view().row(y)[static_cast<std::size_t>(x)];
  }
};
constexpr std::uint32_t kRed = 0xffff0000;
constexpr std::uint32_t kBlue = 0xff0000ff;
constexpr std::uint32_t kBlack = 0xff000000;
} // namespace

TEST_CASE("Videl: 640 x 480 in 16 colours on a VGA monitor", "[falcon030]") {
  Bench bench(Monitor::kVga);
  bench.colour(0, 0xff000000);
  bench.colour(1, 0x000000ff);
  bench.ram[0] = 0x80;                  // the first pixel
  bench.ram[480 * 320 - 7] = 0x01;      // and the last
  bench.set(kVga16, 0);
  CHECK(bench.videl.line_rate() == 3146875);
  CHECK(bench.videl.field_rate() == 5994);
  CHECK(bench.pulses == 480);
  const auto view = bench.videl.view();
  CHECK(view.width == 704);
  CHECK(view.height == 528);
  CHECK(bench.pixel(32, 24) == kBlue);
  CHECK(bench.pixel(33, 24) == kRed);
  CHECK(bench.pixel(31, 24) == kBlack);
  CHECK(bench.pixel(671, 503) == kBlue);
  CHECK(bench.pixel(670, 503) == kRed);
  CHECK(bench.pixel(671, 504) == kBlack);
}

TEST_CASE("Videl: true colour, its lines and pixels doubled", "[falcon030]") {
  Bench bench(Monitor::kVga);
  bench.ram[2] = 0xf8; // the second pixel of 320
  bench.ram[641] = 0x1f; // and the first of the second line
  bench.set(kVgaTrue, 0x100);
  CHECK(bench.pixel(34, 24) == kRed);
  CHECK(bench.pixel(35, 25) == kRed);
  CHECK(bench.pixel(33, 24) == kBlack);
  CHECK(bench.pixel(36, 24) == kBlack);
  CHECK(bench.pixel(32, 26) == kBlue);
  CHECK(bench.pixel(32, 27) == kBlue);
}

TEST_CASE("Videl: ST low on a VGA monitor, with the ST's palette", "[falcon030]") {
  Bench bench(Monitor::kVga);
  bench.word(0x40, 0x0f00);
  bench.word(0x42, 0x000f);
  bench.ram[0] = 0x80;
  bench.set(kVgaStLow, -1);
  CHECK(bench.videl.line_rate() == 3146875);
  CHECK(bench.pulses == 400);
  CHECK(bench.pixel(32, 64) == kBlue);
  CHECK(bench.pixel(33, 65) == kBlue);
  CHECK(bench.pixel(34, 64) == kRed);
}

TEST_CASE("Videl: a PAL monitor shows the borders round the display", "[falcon030]") {
  Bench bench(Monitor::kRgb);
  bench.colour(0, 0xff000000);
  bench.colour(1, 0x000000ff);
  bench.ram[0] = 0x80;
  bench.set(kPal16, 0);
  CHECK(bench.videl.field_rate() == 5005);
  CHECK(bench.pulses == 200);
  const auto view = bench.videl.view();
  CHECK(view.width == 840);
  CHECK(view.height == 568);
  // the display's first pixel, on both rows of its line, and the border before it
  int column = 0;
  while (column < view.width && bench.pixel(column, 82) != kBlue) {
    ++column;
  }
  CHECK(column == 80);
  CHECK(bench.pixel(column, 83) == kBlue);
  CHECK(bench.pixel(column - 1, 82) == kRed);
  CHECK(bench.pixel(column, 81) == kRed);
  CHECK(bench.pixel(1, 4) == kRed);
}

TEST_CASE("Videl: an interlaced picture has every other line from each field", "[falcon030]") {
  Bench bench(Monitor::kRgb);
  bench.colour(0, 0xff000000);
  bench.colour(1, 0x000000ff);
  for (std::size_t line = 0; line < 400; line += 2) {
    for (std::size_t x = 0; x < 320; x += 8) {
      bench.ram[line * 320 + x] = 0xff;
      bench.ram[line * 320 + x + 1] = 0xff;
    }
  }
  bench.set(kPalWoven, 0);
  bench.fields(2);
  CHECK(bench.videl.field_rate() == 5013);
  int lit = 0;
  for (int y = 0; y < 568; ++y) {
    lit += bench.pixel(420, y) == kBlue ? 1 : 0;
  }
  CHECK(lit == 200);
  int first = 0;
  while (first < 568 && bench.pixel(420, first) != kBlue) {
    ++first;
  }
  CHECK(bench.pixel(420, first + 1) == kRed);
  CHECK(bench.pixel(420, first + 2) == kBlue);
}

TEST_CASE("Videl: true colour on a PAL monitor", "[falcon030]") {
  Bench bench(Monitor::kRgb);
  for (std::size_t i = 0; i < 640; i += 2) {
    bench.ram[i] = 0xf8;
  }
  bench.set(kPalTrue, 0x100);
  int columns = 0;
  for (int x = 0; x < 840; ++x) {
    columns += bench.pixel(x, 82) == kRed ? 1 : 0;
  }
  CHECK(columns == 640);
}

TEST_CASE("Videl: a program that sets nothing still gets its fields", "[falcon030]") {
  Bench bench(Monitor::kVga);
  bench.fields(2);
  CHECK(bench.length == 2048 * 313);
  CHECK(bench.pixel(300, 300) == kBlack);
}

} // namespace vitrine::cores::falcon030

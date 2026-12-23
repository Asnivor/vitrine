// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/atari030/tt_video.h"

#include "cores/atari030/clocks.h"

#include <catch2/catch_test_macros.hpp>

#include <vector>

namespace vitrine::cores::atari030 {
namespace {
constexpr int kMode = 0x62;
constexpr int kStMode = 0x60;

struct Bench {
  TtVideo video;
  std::vector<std::uint8_t> ram = std::vector<std::uint8_t>(512 * 1024);
  int lines = 0;
  int pulses = 0;
  std::int64_t field_length = 0;

  Bench() { video.reset(0); }

  // Runs to the next field's start and counts what the beam did.
  void field() {
    lines = 0;
    pulses = 0;
    const std::int64_t start = last_;
    for (;;) {
      last_ = video.next_event();
      const auto events = video.step(ram);
      lines += events.line ? 1 : 0;
      pulses += events.display && video.display() ? 1 : 0;
      if (events.field) {
        field_length = last_ - start;
        return;
      }
    }
  }
  [[nodiscard]] std::uint32_t pixel(int x, int y) const {
    const int width = video.high() ? TtVideo::kHighWidth : TtVideo::kWidth;
    return video.pixels()[y * width + x];
  }
  void colour(int index, int value) {
    video.write_palette(index * 2, static_cast<std::uint8_t>(value >> 8));
    video.write_palette(index * 2 + 1, static_cast<std::uint8_t>(value));
  }

private:
  std::int64_t last_ = 0;
};
} // namespace

TEST_CASE("TT video: each mode's raster and the lines its timers count", "[atari030]") {
  struct Case {
    int mode, lines, pulses, line;
  };
  for (const auto& [mode, lines, pulses, line] :
       {Case{0, 526, 200, 1016}, Case{1, 526, 200, 1016}, Case{2, 526, 400, 1016}, Case{4, 526, 480, 1016},
        Case{6, 1002, 960, 448}, Case{7, 526, 480, 1016}}) {
    CAPTURE(mode);
    Bench bench;
    bench.video.write(kMode, static_cast<std::uint8_t>(mode));
    bench.field();
    bench.field();
    CHECK(bench.lines == lines);
    CHECK(bench.pulses == pulses);
    CHECK(bench.field_length == static_cast<std::int64_t>(lines) * line);
  }
}

TEST_CASE("TT video: the ST's mode register and the TT's are one", "[atari030]") {
  TtVideo video;
  video.reset(0);
  video.write(kStMode, 1);
  CHECK(video.read(kMode, 0) == 1);
  video.write(kMode, 2);
  CHECK(video.read(kStMode, 0) == 2);
  video.write(kMode, 7);
  CHECK(video.read(kStMode, 0) == 0);
}

TEST_CASE("TT video: an ST colour is a TT colour in the bank chosen, and reads back", "[atari030]") {
  TtVideo video;
  video.reset(0);
  video.write(kMode + 1, 3); // bank 3
  video.write(0x42, 0x07);   // colour 1: red 7, green 8 (the ST's lowest bit), blue F
  video.write(0x43, 0x8f);
  CHECK(video.read_palette(49 * 2) == 0x0e);
  CHECK(video.read_palette(49 * 2 + 1) == 0x1f);
  CHECK(video.read(0x42, 0) == 0x07);
  CHECK(video.read(0x43, 0) == 0x8f);
}

TEST_CASE("TT low shows eight planes in 256 colours, each pixel twice as wide", "[atari030]") {
  Bench bench;
  bench.video.write(kMode, 7);
  bench.colour(0x81, 0xf80);
  bench.ram[0] = 0x80;      // the first pixel: plane 0...
  bench.ram[14] = 0x80;     // ...and plane 7
  bench.ram[320 + 1] = 1;   // the sixteenth pixel of the second line
  bench.colour(1, 0x00f);
  bench.field();
  bench.field();
  CHECK(bench.pixel(32, 16) == 0xffff8800);
  CHECK(bench.pixel(33, 16) == 0xffff8800);
  CHECK(bench.pixel(34, 16) == 0xff000000);
  CHECK(bench.pixel(32 + 30, 17) == 0xff0000ff);
  CHECK(bench.pixel(32 + 31, 17) == 0xff0000ff);
  // the greys, and colour 0 holding what is before it
  bench.video.write(kMode, 0x97);
  bench.colour(0x81, 0x0c0);
  bench.field();
  bench.field();
  CHECK(bench.pixel(32, 16) == 0xffc0c0c0);
  CHECK(bench.pixel(500, 16) == 0xffc0c0c0);
}

TEST_CASE("TT high is black on white whatever the colours are", "[atari030]") {
  Bench bench;
  bench.video.write(kMode, 6);
  bench.ram[159] = 1; // the last pixel of the first line
  bench.field();
  bench.field();
  CHECK(bench.pixel(32 + 1279, 16) == 0xff000000);
  CHECK(bench.pixel(32 + 1278, 16) == 0xffffffff);
  CHECK(bench.pixel(32, 17) == 0xffffffff);
}

TEST_CASE("TT video: the counter follows the beam from the base", "[atari030]") {
  Bench bench;
  bench.video.write(kMode, 4);
  bench.video.write(0x01, 0x01);
  bench.video.write(0x03, 0x23);
  bench.video.write(0x0d, 0x4f); // on a boundary of eight
  CHECK(bench.video.read(0x0d, 0) == 0x48);
  bench.field();
  CHECK(bench.video.read(0x05, 0) == 0x01);
  CHECK(bench.video.read(0x07, 0) == 0x23);
  CHECK(bench.video.read(0x09, 0) == 0x48);
  // half way along the first line shown
  while (!bench.video.display()) {
    (void)bench.video.step(bench.ram);
  }
  const auto middle = bench.video.next_event() - 320;
  const int address = bench.video.read(0x07, middle) * 256 + bench.video.read(0x09, middle);
  CHECK(address == 0x2348 + 160);
}

} // namespace vitrine::cores::atari030

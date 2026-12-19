// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/archimedes/vidc.h"

#include <catch2/catch_test_macros.hpp>

namespace {
using namespace vitrine::cores::archimedes;

TEST_CASE("VIDC border, direct colour and cursor at the beam position", "[archimedes]") {
  Vidc video;
  Memc memory(0x80000);
  memory.program(Memc::kRegisters | (7 << 17) | Memc::kVideoEnable);
  memory.program(Memc::kRegisters | (3 << 17) | 4);
  std::vector<std::uint8_t> ram(0x80000);
  ram[0] = 0xf1;
  ram[16] = 2;
  const auto timing = [&](unsigned index, unsigned value) { video.write((index << 24) | (value << 14)); };
  video.write(0xe000000c); // 8 MHz, 8 bpp
  video.write(0x4000000f); // red border
  video.write(0x48000f00); // blue cursor
  video.write(0x04000737); // low bits all set
  timing(Vidc::HorizontalBorder, 0);
  timing(Vidc::HorizontalBorderEnd, 48);
  timing(Vidc::HorizontalDisplay, 2);
  timing(Vidc::HorizontalEnd, 10);
  timing(Vidc::VerticalBorder, 0);
  timing(Vidc::VerticalBorderEnd, 4);
  timing(Vidc::VerticalDisplay, 1);
  timing(Vidc::VerticalEnd, 2);
  timing(Vidc::VerticalCursor, 1);
  timing(Vidc::VerticalCursorEnd, 2);
  video.write(0x98000000 | (4 << 13));
  video.advance(1536, memory, ram);
  auto row = video.video().row(1);
  CHECK(row[0] == 0xffff0000);
  CHECK(row[8] == 0xffffffff);
  CHECK(row[9] == 0xff0000ff);
  CHECK(row[10] == 0xff000000);
  CHECK(row[24] == 0xffff0000);
}

TEST_CASE("VIDC programmed scan period and stereo DAC", "[archimedes]") {
  Vidc video;
  Memc memory(0x80000);
  std::vector<std::uint8_t> ram(0x80000, 0);
  memory.program(Memc::kRegisters | (7 << 17) | Memc::kSoundEnable);
  video.write(0xa0000000 | (319 << 14)); // 320 lines
  video.write(0x80000000 | (249 << 14)); // 500 pixels at 8 MHz
  video.write(0xc0000107);               // 8 microseconds per sample
  video.write(0x64000001);               // channel 0 hard left
  ram[0] = 0xfe;
  CHECK(video.period() == 160000);
  CHECK(Vidc::amplitude(0x20) == 16);
  CHECK(Vidc::amplitude(0xff) == -3952);
  video.advance(160000, memory, ram);
  CHECK(video.frames() == 1);
  const auto audio = video.end_audio();
  CHECK(audio.frames() == 960);
  bool heard = false;
  bool right = false;
  for (std::size_t i = 0; i < audio.samples.size(); i += 2) {
    heard |= audio.samples[i] != 0;
    right |= audio.samples[i + 1] != 0;
  }
  CHECK(heard);
  CHECK_FALSE(right);
}
} // namespace

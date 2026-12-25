// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/riscpc/vidc20.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <vector>

using namespace vitrine::cores::riscpc;

namespace {

// VGA's 640 by 480, with the registers' values less what the chip adds to them.
void set_vga(Vidc20& vidc, unsigned depth) {
  vidc.write(0x80000000 | (800 - 8));
  vidc.write(0x81000000 | (96 - 8));
  vidc.write(0x82000000 | (144 - 12));
  vidc.write(0x83000000 | (144 - 18));
  vidc.write(0x84000000 | (784 - 18));
  vidc.write(0x85000000 | (784 - 12));
  vidc.write(0x90000000 | (525 - 2));
  vidc.write(0x91000000 | (2 - 1));
  vidc.write(0x92000000 | (35 - 1));
  vidc.write(0x93000000 | (35 - 1));
  vidc.write(0x94000000 | (515 - 1));
  vidc.write(0x95000000 | (515 - 1));
  vidc.write(0xC0001000);                // the converters on
  vidc.write(0xE0000000 | 2 | depth << 5); // the reference itself is the pixels' clock
}

} // namespace

TEST_CASE("VIDC20: a VGA mode's rates and size", "[riscpc]") {
  Vidc20 vidc(24);
  set_vga(vidc, 3);
  CHECK(vidc.line_bytes() == 0); // in the flyback
  CHECK(vidc.line_centihz() == 24'000'000LL * 100 / 800);
  for (int line = 0; line < 35; ++line) {
    CHECK_FALSE(vidc.next_line());
  }
  CHECK(vidc.line_bytes() == 640);
  CHECK_FALSE(vidc.flyback());
  const auto video = vidc.video();
  CHECK(video.width == 640);
  CHECK(video.height == 480);
  int lines = 35;
  while (!vidc.next_line()) {
    ++lines;
  }
  CHECK(lines == 524);
}

TEST_CASE("VIDC20: the palette, and 1, 8 and 32 bits to a pixel", "[riscpc]") {
  Vidc20 vidc(24);
  set_vga(vidc, 3);
  vidc.write(0x10000000 | 5); // palette address
  vidc.write(0x000000FF);     // red
  vidc.write(0x0000FF00);     // then green, in the next
  for (int line = 0; line < 35; ++line) {
    (void)vidc.next_line();
  }
  std::vector<std::uint8_t> data(640, 5);
  data[1] = 6;
  vidc.draw_line(data, {}, true);
  CHECK(vidc.video().pixels[0] == 0xFFFF0000);
  CHECK(vidc.video().pixels[1] == 0xFF00FF00);

  vidc.write(0x10000000);
  for (std::uint32_t i = 0; i < 256; ++i) {
    vidc.write(i * 0x010101); // straight through
  }
  vidc.write(0xE0000000 | 2 | 6u << 5);
  std::vector<std::uint8_t> deep(2560, 0);
  deep[0] = 0x12;
  deep[1] = 0x34;
  deep[2] = 0x56;
  vidc.draw_line(deep, {}, true);
  CHECK(vidc.video().pixels[0] == 0xFF123456);
}

TEST_CASE("VIDC20: the logarithmic samples", "[riscpc]") {
  CHECK(Vidc20::amplitude(0x00) == 0);
  CHECK(Vidc20::amplitude(0x02) == 1);
  CHECK(Vidc20::amplitude(0x03) == -1);
  CHECK(Vidc20::amplitude(0xFE) == 3952);
}

TEST_CASE("VIDC20: the queue of sound asks for more when it is empty", "[riscpc]") {
  Vidc20 vidc(24);
  vidc.write(0xB1000004); // the 8-bit system
  vidc.write(0xB0000000 | 6);
  std::int64_t now = 0;
  CHECK(vidc.play_sound(now));
  const std::array<std::uint8_t, 16> bytes{};
  vidc.fill_sound(bytes);
  CHECK_FALSE(vidc.play_sound(now));
  CHECK(vidc.sound_event() == 16 * 8 * kTicksPerMicrosecond);
  now = vidc.sound_event();
  CHECK(vidc.play_sound(now));
}

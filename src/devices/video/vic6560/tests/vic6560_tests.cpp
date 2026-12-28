// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The VIC (6560/6561): the frame's length on each chip, the raster register (and the 6560's 37-cycle lead), a
// character drawn where the screen origin puts it with its colours and multicolour, the colour registers' timing,
// the voices' periods, the light pen latch, interlace and a state round trip.

#include "devices/video/vic6560/vic6560.h"
#include "devices/video/vic6560/vic6560_palette.h"
#include "devices/sound/synth/band_limited_synth.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <vector>

using namespace vitrine::devices;

namespace {

// The VIC-20's wiring of the chip's bus: VIC $0000-$0FFF the character ROM ($8000), $1400 the colour RAM ($9400),
// $2000-$23FF and $3000-$3FFF the RAM at $0000 and $1000.
struct Harness {
  std::vector<std::uint8_t> ram = std::vector<std::uint8_t>(0x2000, 0);
  std::array<std::uint8_t, 0x1000> char_rom{};
  std::array<std::uint8_t, 0x400> colour{};
  Vic6560 vic;

  explicit Harness(Vic6560::Chip chip) : vic(chip) {
    // character n: every line the bits of n (so character $FF is solid, $00 empty)
    for (std::size_t i = 0; i < char_rom.size(); ++i) {
      char_rom[i] = static_cast<std::uint8_t>(i >> 3);
    }
    Vic6560::Bus bus;
    for (int p = 0; p < 4; ++p) {
      bus.pages[static_cast<std::size_t>(p)] = char_rom.data() + p * 0x400;
    }
    bus.pages[5] = colour.data();
    bus.pages[8] = ram.data();
    for (int p = 12; p < 16; ++p) {
      bus.pages[static_cast<std::size_t>(p)] = ram.data() + (p - 8) * 0x400;
    }
    bus.colour = colour.data();
    vic.set_bus(bus);
    vic.power_on();
  }
  // the KERNAL's set-up: 22 x 23 characters, the screen at $1E00 ($9005 $F0, $9002 bit 7), colour RAM at $9600,
  // characters at $8000
  void kernal_screen() {
    const bool pal = vic.pal();
    const std::array<std::uint8_t, 16> regs = {static_cast<std::uint8_t>(pal ? 0x0C : 0x05),
                                               static_cast<std::uint8_t>(pal ? 0x26 : 0x19),
                                               0x96, 0x2E, 0x00, 0xF0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                                               0x00, 0x00, 0x00, 0x1B};
    for (int r = 0; r < 16; ++r) {
      write(r, regs[static_cast<std::size_t>(r)]);
    }
  }
  // a write, as the CPU makes them: a cycle each
  void write(int reg, std::uint8_t value) {
    vic.write(reg, value);
    vic.tick();
  }
  void run(int cycles) {
    for (int i = 0; i < cycles; ++i) {
      vic.tick();
    }
  }
  // the next frame, whole
  void run_frame() {
    for (int guard = 0; guard < 400 * 71; ++guard) {
      vic.tick();
      if (vic.take_frame_done()) {
        return;
      }
    }
    FAIL("no frame");
  }
  [[nodiscard]] std::uint8_t pixel(int x, int y) const {
    return vic.frame()[static_cast<std::size_t>(y) * static_cast<std::size_t>(vic.frame_width()) +
                       static_cast<std::size_t>(x)];
  }
};

} // namespace

TEST_CASE("VIC: a frame is 312 lines of 71 cycles on the 6561, 261 of 65 on the 6560", "[vic6560]") {
  for (const auto chip : {Vic6560::Chip::Pal6561, Vic6560::Chip::Ntsc6560}) {
    Harness h(chip);
    h.run_frame();
    const auto start = h.vic.cycles();
    h.run_frame();
    const auto per_frame = h.vic.cycles() - start;
    if (chip == Vic6560::Chip::Pal6561) {
      CHECK(per_frame == 71u * 312u);
      CHECK(h.vic.last_frame_lines() == 312);
    } else {
      CHECK(per_frame == 65u * 261u);
      CHECK(h.vic.last_frame_lines() == 261);
    }
  }
}

TEST_CASE("VIC: the raster register counts lines in twos; the 6560's leads the chip by 37 cycles", "[vic6560]") {
  Harness pal(Vic6560::Chip::Pal6561);
  pal.run_frame();
  // run to the start of line 100 as the chip draws it
  while (!(pal.vic.line() == 100 && pal.vic.cycle() == 0)) {
    pal.vic.tick();
  }
  CHECK(pal.vic.read(4) == 50);
  CHECK((pal.vic.read(3) & 0x80) == 0);
  pal.run(71);
  CHECK(pal.vic.read(4) == 50);
  CHECK((pal.vic.read(3) & 0x80) != 0);

  Harness ntsc(Vic6560::Chip::Ntsc6560);
  ntsc.run_frame();
  while (!(ntsc.vic.line() == 100 && ntsc.vic.cycle() == 0)) {
    ntsc.vic.tick();
  }
  // 37 cycles ahead, less line 0's 33-cycle shortfall: line 100 begins at the chip's cycle 61 of its line 99... the
  // register reads the chip's line + 0 here, and moves on 28 cycles in
  const int at_start = ntsc.vic.raster_line();
  ntsc.run(27);
  CHECK(ntsc.vic.raster_line() == at_start);
  ntsc.run(1);
  CHECK(ntsc.vic.raster_line() == at_start + 1);
}

TEST_CASE("VIC: the KERNAL's screen draws a character where its origin puts it", "[vic6560]") {
  for (const auto chip : {Vic6560::Chip::Pal6561, Vic6560::Chip::Ntsc6560}) {
    Harness h(chip);
    h.kernal_screen();
    // the screen's first character solid ($FF), in red (2); the second empty, in multicolour with colour 5
    h.ram[0x1E00] = 0xFF;
    h.colour[0x200] = 2;
    h.ram[0x1E01] = 0x1B;  // %00011011: background, border, the character's colour, aux
    h.colour[0x201] = 0x08 | 5;
    h.write(0x0E, 0x70);  // aux colour 7
    h.run_frame();
    h.run_frame();
    const int x0 = 4 * (chip == Vic6560::Chip::Pal6561 ? 0x0C : 0x05);
    const int y0 = 2 * (chip == Vic6560::Chip::Pal6561 ? 0x26 : 0x19);
    // the character's 8x8, and the border before it and above it
    CHECK(h.pixel(x0 - 1, y0) == 3);  // border cyan ($1B & 7)
    CHECK(h.pixel(x0, y0 - 1) == 3);
    for (int y = 0; y < 8; ++y) {
      for (int x = 0; x < 8; ++x) {
        CHECK(h.pixel(x0 + x, y0 + y) == 2);
      }
    }
    // the multicolour character: two pixels each of background (1), border (3), its colour (5), aux (7)
    const std::array<std::uint8_t, 8> mc = {1, 1, 3, 3, 5, 5, 7, 7};
    for (int x = 0; x < 8; ++x) {
      CHECK(h.pixel(x0 + 8 + x, y0) == mc[static_cast<std::size_t>(x)]);
    }
    // the third character: screen code 0, empty: the background (white, 1)
    CHECK(h.pixel(x0 + 16, y0) == 1);
    // reverse ($900F bit 3 clear): the empty character is the character's colour
    h.write(0x0F, 0x13);
    h.colour[0x202] = 6;
    h.run_frame();
    h.run_frame();
    CHECK(h.pixel(x0 + 16, y0) == 6);
    CHECK(h.pixel(x0, y0) == 1);  // and the solid one the background
  }
}

TEST_CASE("VIC: a colour written in a cycle shows from the second pixel of the next, reverse from the fourth",
          "[vic6560]") {
  Harness h(Vic6560::Chip::Pal6561);
  h.kernal_screen();
  h.run_frame();
  // in the border, mid-line: the border changes from cyan to black at one pixel
  while (!(h.vic.line() == 40 && h.vic.cycle() == 30)) {
    h.vic.tick();
  }
  h.vic.write(0x0F, 0x18);
  h.run_frame();
  // the write followed cycle 30's tick: cycle 31's pixels are at 4 * (31 - 7) = 96
  CHECK(h.pixel(96, 40) == 3);
  CHECK(h.pixel(97, 40) == 0);
}

TEST_CASE("VIC: the voices' square waves and the noise", "[vic6560]") {
  Harness h(Vic6560::Chip::Pal6561);
  // bass at $F0 (127 - $70 = 15 steps of 16 cycles): a half-period of 8 steps of the shift register
  h.vic.write(0x0A, 0xF0);
  h.vic.write(0x0E, 0x0F);
  h.run(20000);
  int changes = 0;
  int first = -1, last = -1;
  std::uint8_t prev = h.vic.voice_outputs() & 1;
  for (int i = 0; i < 3840 * 4; ++i) {
    h.vic.tick();
    const std::uint8_t now = h.vic.voice_outputs() & 1;
    if (now != prev) {
      if (first < 0) {
        first = i;
      }
      last = i;
      ++changes;
    }
    prev = now;
  }
  CHECK(changes == 8);  // four whole periods
  CHECK(last - first == 7 * 1920);
  // soprano, 4 cycles a step: $FE gives the fastest
  h.vic.write(0x0A, 0x00);
  h.vic.write(0x0C, 0xFE);
  h.run(1000);
  changes = 0;
  prev = (h.vic.voice_outputs() >> 2) & 1;
  for (int i = 0; i < 640; ++i) {
    h.vic.tick();
    const std::uint8_t now = (h.vic.voice_outputs() >> 2) & 1;
    changes += now != prev ? 1 : 0;
    prev = now;
  }
  CHECK(changes == 20);  // a half-period of 8 x 4 cycles
  // the noise voice changes, irregularly, only while on
  h.vic.write(0x0C, 0x00);
  h.vic.write(0x0D, 0xF0);
  h.run(1000);
  changes = 0;
  prev = (h.vic.voice_outputs() >> 3) & 1;
  for (int i = 0; i < 20000; ++i) {
    h.vic.tick();
    const std::uint8_t now = (h.vic.voice_outputs() >> 3) & 1;
    changes += now != prev ? 1 : 0;
    prev = now;
  }
  CHECK(changes > 10);
  // the DAC: silence at volume 0, rising with voices on and volume
  CHECK(Vic6560::dac_level(0, 0) == 0);
  CHECK(Vic6560::dac_level(1, 15) > Vic6560::dac_level(0, 15));
  CHECK(Vic6560::dac_level(4, 15) > Vic6560::dac_level(3, 15));
  CHECK(Vic6560::dac_level(1, 15) > Vic6560::dac_level(1, 8));
}

TEST_CASE("VIC: the level steps reach the synth", "[vic6560]") {
  Harness h(Vic6560::Chip::Ntsc6560);
  StereoSynth synth(4096);
  synth.set_rates(1'022'727.0, 44'100.0);
  h.vic.set_synth(&synth);
  h.vic.write(0x0B, 0xE0);
  h.vic.write(0x0E, 0x0F);
  h.vic.reset_audio_clock();
  h.run(17045);
  const auto samples = synth.end_frame(h.vic.audio_clock());
  int peak = 0;
  for (const auto s : samples) {
    peak = std::max(peak, s < 0 ? -s : static_cast<int>(s));
  }
  CHECK(samples.size() / 2 >= 734);
  CHECK(peak > 1000);
}

TEST_CASE("VIC: the light pen latches the beam's place once a frame", "[vic6560]") {
  Harness h(Vic6560::Chip::Pal6561);
  h.run_frame();
  while (!(h.vic.line() == 120 && h.vic.cycle() == 40)) {
    h.vic.tick();
  }
  h.vic.set_light_pen(true);
  h.run(3);
  CHECK(h.vic.read(7) == 60);
  const std::uint8_t x = h.vic.read(6);
  CHECK(x >= 80);
  CHECK(x <= 86);
  // held: no new latch until the next frame
  h.run(71 * 10);
  CHECK(h.vic.read(7) == 60);
  h.vic.set_light_pen(false);
  h.run_frame();
  while (!(h.vic.line() == 200 && h.vic.cycle() == 10)) {
    h.vic.tick();
  }
  h.vic.set_light_pen(true);
  h.run(3);
  CHECK(h.vic.read(7) == 100);
}

TEST_CASE("VIC: interlace on the 6560 alternates 263- and 262-line fields", "[vic6560]") {
  Harness h(Vic6560::Chip::Ntsc6560);
  h.vic.write(0, 0x85);
  h.run_frame();
  h.run_frame();
  const int a = h.vic.last_frame_lines();
  h.run_frame();
  const int b = h.vic.last_frame_lines();
  CHECK(a + b == 525);
  CHECK(h.vic.interlaced());
  // the 6561 has no interlace
  Harness p(Vic6560::Chip::Pal6561);
  p.vic.write(0, 0x8C);
  p.run_frame();
  p.run_frame();
  CHECK(!p.vic.interlaced());
  CHECK(p.vic.last_frame_lines() == 312);
}

TEST_CASE("VIC: a state round trip resumes the same picture", "[vic6560]") {
  Harness a(Vic6560::Chip::Pal6561);
  a.kernal_screen();
  for (int i = 0; i < 0x200; ++i) {
    a.ram[0x1E00 + static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(i * 7);
    a.colour[0x200 + static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(i & 15);
  }
  a.vic.write(0x0B, 0xC0);
  a.vic.write(0x0E, 0x3F);
  a.run(12345);
  std::vector<std::byte> bytes;
  auto w = vitrine::emu::StateArchive::writer(bytes);
  a.vic.sync_state(w);
  Harness b(Vic6560::Chip::Pal6561);
  b.ram = a.ram;
  b.colour = a.colour;
  auto r = vitrine::emu::StateArchive::reader(bytes);
  b.vic.sync_state(r);
  a.run_frame();
  b.run_frame();
  const auto size = static_cast<std::size_t>(a.vic.frame_width()) * 312;
  CHECK(std::equal(a.vic.frame(), a.vic.frame() + size, b.vic.frame()));
  CHECK(a.vic.voice_outputs() == b.vic.voice_outputs());
}

TEST_CASE("VIC: the palettes", "[vic6560]") {
  const auto pal = vic6560_rgb_palette(Vic6560::Chip::Pal6561);
  const auto ntsc = vic6560_rgb_palette(Vic6560::Chip::Ntsc6560);
  CHECK(pal[0] == 0xFF000000u);
  CHECK(pal[1] == 0xFFFFFFFFu);
  CHECK(ntsc[0] == 0xFF000000u);
  // red is red, blue is blue
  const auto r = [](std::uint32_t c) { return static_cast<int>((c >> 16) & 0xFF); };
  const auto b = [](std::uint32_t c) { return static_cast<int>(c & 0xFF); };
  CHECK(r(pal[2]) > b(pal[2]));
  CHECK(b(pal[6]) > r(pal[6]));
  CHECK(r(ntsc[2]) > b(ntsc[2]));
  CHECK(b(ntsc[6]) > r(ntsc[6]));
  // the PAL lines' own chroma differs, and averages to the mean
  const auto& s = vic6560_signals(Vic6560::Chip::Pal6561);
  CHECK(s.odd[2].angle != s.even[2].angle);
}

TEST_CASE("VIC: register offsets beyond $900F address the low four bits", "[vic6560]") {
  Harness h(Vic6560::Chip::Pal6561);
  h.vic.write(16, 0xA5);
  h.vic.write(-1, 0x5A);

  // $9010 addresses $9000, and $900F is masked by -1 and 0x0F to register $900F.
  CHECK(h.vic.peek(0) == 0xA5);
  CHECK(h.vic.peek(15) == 0x5A);
  CHECK(h.vic.read(16) == 0xA5);
}

TEST_CASE("VIC: paddles are sampled at the 512-cycle boundary", "[vic6560]") {
  Harness h(Vic6560::Chip::Pal6561);
  h.run(511);
  CHECK(h.vic.read(8) == 0xFF);
  CHECK(h.vic.read(9) == 0xFF);

  h.vic.set_pots(0x12, 0x34);
  h.run(1);
  CHECK(h.vic.read(8) == 0xFF);
  CHECK(h.vic.read(9) == 0xFF);
  h.run(1);
  CHECK(h.vic.read(8) == 0x12);
  CHECK(h.vic.read(9) == 0x34);
}

TEST_CASE("VIC: an empty bus page retains the CPU V-bus byte and colour nibble", "[vic6560]") {
  Harness h(Vic6560::Chip::Pal6561);
  h.vic.set_bus(Vic6560::Bus{});
  h.vic.cpu_bus(0xA5, 0x09);

  CHECK(h.vic.vbus() == 0xA5);
  CHECK(h.vic.vbus_high() == 9);
  h.run(1);
  CHECK(h.vic.vbus() == 0xA5);
  CHECK(h.vic.vbus_high() == 9);
}

TEST_CASE("VIC: a savestate resumes sound and raster state in flight", "[vic6560]") {
  Harness a(Vic6560::Chip::Pal6561);
  a.vic.write(0x0A, 0xF0);
  a.vic.write(0x0E, 0x0F);
  a.run(12345);

  std::vector<std::byte> bytes;
  auto w = vitrine::emu::StateArchive::writer(bytes);
  a.vic.sync_state(w);

  Harness b(Vic6560::Chip::Pal6561);
  auto r = vitrine::emu::StateArchive::reader(bytes);
  b.vic.sync_state(r);

  a.run(1500);
  b.run(1500);
  CHECK(a.vic.cycles() == b.vic.cycles());
  CHECK(a.vic.line() == b.vic.line());
  CHECK(a.vic.cycle() == b.vic.cycle());
  CHECK(a.vic.raster_line() == b.vic.raster_line());
  CHECK(a.vic.voice_outputs() == b.vic.voice_outputs());
  CHECK(a.vic.audio_clock() == b.vic.audio_clock());
}

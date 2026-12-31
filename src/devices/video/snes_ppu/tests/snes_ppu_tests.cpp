// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Super Nintendo's picture chips by themselves: the beam, the memories behind the registers, layers, objects, and
// the turned layer. The console's own test cartridge is in tests/roms/snes.

#include "devices/video/snes_ppu/snes_ppu.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <random>
#include <vector>

using vitrine::devices::SnesBeam;
using vitrine::devices::SnesPpu;

namespace {

constexpr int kFrame = SnesBeam::kNtscLines * SnesBeam::kLineClocks;

struct Bench {
  SnesPpu chip{false};

  Bench() {
    chip.power_on();
    chip.write(0x00, 0x8F); // dark, while it is set up
    for (unsigned number = 1; number < 0x34; ++number) {
      write_twice(number, 0);
    }
    chip.write(0x15, 0x80);
    color(1, 0x001F);
    color(17, 0x03E0);
    color(129, 0x7C00);
  }
  void write_twice(unsigned number, unsigned value) {
    chip.write(number, static_cast<std::uint8_t>(value));
    chip.write(number, static_cast<std::uint8_t>(value >> 8));
  }
  void color(std::uint8_t index, unsigned value) {
    chip.write(0x21, index);
    write_twice(0x22, value);
  }
  void video(unsigned address, std::initializer_list<unsigned> words) {
    chip.write(0x16, static_cast<std::uint8_t>(address));
    chip.write(0x17, static_cast<std::uint8_t>(address >> 8));
    for (const unsigned word : words) {
      chip.write(0x18, static_cast<std::uint8_t>(word));
      chip.write(0x19, static_cast<std::uint8_t>(word >> 8));
    }
  }
  // Puts the picture on, and gives the second one.
  SnesPpu::Picture show() {
    chip.write(0x00, 0x0F);
    chip.run(2 * kFrame);
    return chip.picture();
  }
};

unsigned dot(const SnesPpu::Picture& picture, int x, int y) {
  return picture.pixels[static_cast<std::size_t>(y * picture.width + x)] & 0xFFFFFF;
}

} // namespace

TEST_CASE("SNES beam: a field's length in both systems", "[snes_ppu]") {
  const auto frame = [](SnesBeam& beam) {
    int clocks = 0;
    do {
      clocks += 2;
    } while (!(beam.tick() && beam.line() == 0));
    return clocks;
  };
  SnesBeam ntsc(false);
  CHECK(frame(ntsc) == kFrame);
  CHECK(frame(ntsc) == kFrame - 4); // the line of 1360 clocks
  CHECK(frame(ntsc) == kFrame);
  SnesBeam pal(true);
  CHECK(frame(pal) == SnesBeam::kPalLines * SnesBeam::kLineClocks);
  CHECK(frame(pal) == SnesBeam::kPalLines * SnesBeam::kLineClocks);
}

TEST_CASE("SNES PPU: what is written to its memories can be read again", "[snes_ppu]") {
  Bench bench;
  bench.video(0x1234, {0xA55A, 0x1357});
  bench.chip.write(0x16, 0x34);
  bench.chip.write(0x17, 0x12);
  (void)bench.chip.read(0x39, 0, true);
  (void)bench.chip.read(0x3A, 0, true);
  CHECK(bench.chip.read(0x39, 0, true) == 0x5A);
  CHECK(bench.chip.read(0x3A, 0, true) == 0xA5);
  CHECK(bench.chip.read(0x39, 0, true) == 0x57);
  bench.color(5, 0x1234);
  bench.chip.write(0x21, 5);
  CHECK(bench.chip.read(0x3B, 0, true) == 0x34);
  CHECK((bench.chip.read(0x3B, 0, true) & 0x7F) == 0x12);
}

TEST_CASE("SNES PPU: the signed product", "[snes_ppu]") {
  Bench bench;
  bench.write_twice(0x1B, 0xFB2E); // -1234
  bench.write_twice(0x1C, 77 << 8);
  CHECK(bench.chip.read(0x34, 0, true) == 0xD6);
  CHECK(bench.chip.read(0x35, 0, true) == 0x8C);
  CHECK(bench.chip.read(0x36, 0, true) == 0xFE);
}

TEST_CASE("SNES PPU: a character of a layer, and an object over it", "[snes_ppu]") {
  Bench bench;
  // mode 1: the first layer's map at 1000h, its characters at 2000h; the third character is full of colour 1
  bench.chip.write(0x05, 0x01);
  bench.chip.write(0x07, 0x10);
  bench.chip.write(0x0B, 0x02);
  bench.video(0x2030, {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0, 0, 0, 0, 0, 0, 0, 0});
  bench.video(0x1000 + 2 * 32 + 4, {0x0003, 0x0403}); // with the colours 0 and 16 before it
  // the same as an object's
  bench.chip.write(0x01, 0x01);
  bench.chip.write(0x02, 0);
  bench.chip.write(0x03, 0);
  for (const int byte : {36, 17, 3, 0x30}) {
    bench.chip.write(0x04, static_cast<std::uint8_t>(byte));
  }
  for (int object = 1; object < 128; ++object) {
    for (const int byte : {0, 240, 0, 0}) {
      bench.chip.write(0x04, static_cast<std::uint8_t>(byte));
    }
  }
  bench.chip.write(0x2C, 0x11);
  const SnesPpu::Picture picture = bench.show();
  REQUIRE(picture.width == 256);
  REQUIRE(picture.height == 224);
  const unsigned red = dot(picture, 33, 20);
  const unsigned green = dot(picture, 47, 20);
  const unsigned blue = dot(picture, 38, 20);
  CHECK((red & 0xFF0000) != 0);
  CHECK((red & 0x00FFFF) == 0);
  CHECK((green & 0x00FF00) != 0);
  CHECK((green & 0xFF00FF) == 0);
  CHECK((blue & 0x0000FF) != 0);
  CHECK((blue & 0xFFFF00) == 0);
  CHECK(dot(picture, 31, 20) == 0);
  CHECK(dot(picture, 48, 20) == 0);
  CHECK(dot(picture, 33, 14) == 0); // the first line of the layer isn't seen
  CHECK(dot(picture, 33, 15) == red);
  CHECK(dot(picture, 33, 23) == 0);
}

TEST_CASE("SNES PPU: the turned layer, twice as large", "[snes_ppu]") {
  Bench bench;
  bench.chip.write(0x05, 0x07);
  // the map's lower bytes: the character 1 in its third column; the character's dots are the upper ones
  bench.video(0x0000, {0x0000, 0x0000, 0x0001, 0x0000});
  bench.chip.write(0x15, 0x80);
  bench.chip.write(0x16, 0x40);
  bench.chip.write(0x17, 0x00);
  for (int index = 0; index < 64; ++index) {
    bench.chip.write(0x19, 1);
  }
  bench.write_twice(0x1B, 0x0080);
  bench.write_twice(0x1E, 0x0080);
  bench.chip.write(0x2C, 0x01);
  const SnesPpu::Picture picture = bench.show();
  CHECK(dot(picture, 31, 4) == 0);
  CHECK(dot(picture, 32, 4) != 0);
  CHECK(dot(picture, 47, 4) != 0);
  CHECK(dot(picture, 48, 4) == 0);
  CHECK(dot(picture, 40, 14) != 0);
  CHECK(dot(picture, 40, 15) == 0);
}

TEST_CASE("SNES PPU: the beam's place, held", "[snes_ppu]") {
  Bench bench;
  bench.chip.run(100 * SnesBeam::kLineClocks + 200);
  bench.chip.latch_place();
  bench.chip.run(5000);
  CHECK(bench.chip.read(0x3C, 0, true) == 50);
  CHECK(bench.chip.read(0x3D, 0, true) == 100);
}

// Two clocks at a time are always drawn dot by dot.
TEST_CASE("SNES PPU: many dots in one go are the same as each by itself", "[snes_ppu]") {
  std::mt19937 random(1990);
  const auto below = [&](std::uint32_t count) { return static_cast<std::uint32_t>(random() % count); };
  const auto state = [](SnesPpu& chip) {
    std::vector<std::byte> bytes;
    auto writer = vitrine::emu::StateArchive::writer(bytes);
    chip.sync_state(writer);
    return bytes;
  };
  for (const bool pal : {false, true}) {
    SnesPpu quick(pal);
    SnesPpu slow(pal);
    quick.power_on();
    slow.power_on();
    const auto write = [&](unsigned number, std::uint32_t value) {
      quick.write(number, static_cast<std::uint8_t>(value));
      slow.write(number, static_cast<std::uint8_t>(value));
    };
    for (int picture = 0; picture < 60; ++picture) {
      CAPTURE(pal, picture);
      const bool sparse = picture % 2 != 0; // many empty dots
      for (SnesPpu* const chip : {&quick, &slow}) {
        std::mt19937 content(static_cast<unsigned>(picture));
        for (std::uint16_t& word : chip->memory())
          word = static_cast<std::uint16_t>(sparse ? content() & content() & content() : content());
        for (std::uint16_t& color : chip->colors())
          color = static_cast<std::uint16_t>(content() & 0x7FFF);
        for (std::uint8_t& byte : chip->objects())
          byte = static_cast<std::uint8_t>(content());
      }
      const unsigned mode = static_cast<unsigned>(picture) & 7;
      write(0x00, 0x0F);
      write(0x33, below(8) == 0 ? below(256) : mode == 7 ? 0x40 : 0);
      for (unsigned number = 0x01; number < 0x33; ++number) {
        if (number == 0x02 || number == 0x04 || (number >= 0x15 && number <= 0x19) || number == 0x22)
          continue; // the memories
        write(number, below(256));
        write(number, number == 0x1B || number == 0x1E ? below(3) : below(256));
      }
      write(0x05, mode | (below(16) << 4));
      write(0x06, below(3) == 0 ? below(256) : 0);
      for (int step = 0; step < 300; ++step) {
        const int clocks = 2 * static_cast<int>(1 + below(below(3) == 0 ? 60 : 1400));
        quick.run(clocks);
        for (int done = 0; done < clocks; done += 2)
          slow.run(2);
        if (step % 25 == 0) {
          const bool same = state(quick) == state(slow);
          REQUIRE(same);
        }
        if (below(3) == 0) {
          const unsigned number = below(4) == 0 ? 0x05 : 0x06 + below(0x2E);
          write(number, number == 0x05 ? (below(4) == 0 ? below(256) : mode) : below(256));
        }
        write(0x00, below(12) == 0 ? below(256) : 0x0F);
      }
    }
  }
}

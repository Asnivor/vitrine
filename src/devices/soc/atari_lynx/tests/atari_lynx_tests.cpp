// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Suzy's arithmetic and sprites, Mikey's timers and serial line, and the cards' pages and memories.

#include "devices/soc/atari_lynx/cartridge.h"
#include "devices/soc/atari_lynx/mikey.h"
#include "devices/soc/atari_lynx/suzy.h"
#include "devices/sound/synth/band_limited_synth.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <span>
#include <stdexcept>
#include <vector>

using namespace vitrine::devices;

namespace {

constexpr std::size_t kPages = 256;

// Every page begins with its number.
std::vector<std::uint8_t> image(std::size_t page) {
  std::vector<std::uint8_t> rom(kPages * page, 0xEE);
  for (std::size_t at = 0; at < kPages; ++at) {
    rom[at * page] = static_cast<std::uint8_t>(at);
  }
  return rom;
}

std::vector<std::uint8_t> with_head(const std::vector<std::uint8_t>& rom, std::size_t page, std::uint8_t rotation,
                                    std::uint8_t eeprom) {
  std::vector<std::uint8_t> file(64);
  std::ranges::copy(std::array<std::uint8_t, 4>{'L', 'Y', 'N', 'X'}, file.begin());
  file[4] = static_cast<std::uint8_t>(page);
  file[5] = static_cast<std::uint8_t>(page >> 8);
  file[8] = 1;
  file[58] = rotation;
  file[60] = eeprom;
  file.insert(file.end(), rom.begin(), rom.end());
  return file;
}

void choose(LynxCartridge& card, unsigned page) {
  for (unsigned bit = 0x80; bit != 0; bit >>= 1) {
    card.set_page_bit((page & bit) != 0);
    card.set_strobe(true);
    card.set_strobe(false);
  }
}

struct Bench {
  Bench() {
    synth.set_rates(16'000'000.0, 48'000.0);
    suzy.power_on();
    mikey.power_on();
  }
  // Suzy alone, with the whole of the bus.
  void draw(std::uint16_t block) {
    suzy.write(0x10, static_cast<std::uint8_t>(block));
    suzy.write(0x11, static_cast<std::uint8_t>(block >> 8));
    suzy.write(0x90, 1);
    suzy.write(0x91, 1);
    for (int step = 0; step < 100'000 && !finished; ++step) {
      suzy.run(8, true);
      finished = suzy.take_finished();
    }
  }
  void rest(unsigned ticks) { // for her arithmetic, while the processor waits
    for (unsigned done = 0; done < ticks; done += 8) {
      suzy.run(8, false);
    }
  }
  void word(std::uint8_t address, unsigned value) {
    suzy.write(address, static_cast<std::uint8_t>(value));
    suzy.write(static_cast<std::uint8_t>(address + 1), static_cast<std::uint8_t>(value >> 8));
  }
  [[nodiscard]] std::uint32_t four(std::uint8_t address) const {
    std::uint32_t value = 0;
    for (int at = 3; at >= 0; --at) {
      value = value << 8 | suzy.peek(static_cast<std::uint8_t>(address + at));
    }
    return value;
  }
  void run(unsigned microseconds) {
    for (unsigned at = 0; at < microseconds; ++at) {
      mikey.run(16, 0);
    }
  }

  std::vector<std::uint8_t> memory = std::vector<std::uint8_t>(0x10000);
  std::span<std::uint8_t, 0x10000> ram{memory};
  LynxCartridge card;
  StereoSynth synth;
  Suzy suzy{ram, card};
  Mikey mikey{ram, card, synth, true};
  bool finished = false;
};

} // namespace

TEST_CASE("Lynx card: pages, and the counter in them", "[atari_lynx]") {
  LynxCartridge card;
  card.insert(image(512));
  choose(card, 0x5A);
  CHECK(card.read(0) == 0x5A);
  CHECK(card.read(0) == 0xEE);
  for (int at = 2; at < 512; ++at) {
    (void)card.read(0);
  }
  CHECK(card.read(0) == 0x5A); // round again
  choose(card, 0xA5);
  CHECK(card.read(0) == 0xA5);
  CHECK(card.read(1) == 0xFF); // no second bank
}

TEST_CASE("Lynx card: what the header says", "[atari_lynx]") {
  LynxCartridge card;
  card.insert(with_head(image(1024), 1024, 2, 1));
  CHECK(card.rotation() == LynxCartridge::Rotation::Left);
  CHECK(card.kept_memory().size() == 128);
  choose(card, 3);
  CHECK(card.peek(0) == 3);
  card.insert(with_head(image(1024), 1024, 1, 0));
  CHECK(card.rotation() == LynxCartridge::Rotation::Right);
  CHECK(card.kept_memory().empty());
  CHECK_FALSE(card.decipher_loader().has_value()); // it isn't in Atari's cipher
  CHECK_THROWS_AS(LynxCartridge::check(std::vector<std::uint8_t>(100)), std::runtime_error);
}

TEST_CASE("Lynx card: larger EEPROMs from byte 60", "[atari_lynx]") {
  LynxCartridge card;
  card.insert(with_head(image(1024), 1024, 0, 2));
  CHECK(card.kept_memory().size() == 256);
  card.insert(with_head(image(1024), 1024, 0, 3));
  CHECK(card.kept_memory().size() == 512);
  card.insert(with_head(image(1024), 1024, 0, 4));
  CHECK(card.kept_memory().size() == 1024);
  card.insert(with_head(image(1024), 1024, 0, 5));
  CHECK(card.kept_memory().size() == 2048);
  card.insert(with_head(image(1024), 1024, 0, 0x83));
  CHECK(card.kept_memory().size() == 512);
  card.insert(with_head(image(1024), 1024, 0, 0x84));
  CHECK(card.kept_memory().size() == 1024);
  card.insert(with_head(image(1024), 1024, 0, 0x85));
  CHECK(card.kept_memory().size() == 2048);
}

TEST_CASE("Lynx card: a program for the memory", "[atari_lynx]") {
  const std::vector<std::uint8_t> file = {0x80, 0x08, 0x02, 0x00, 0x00, 0x0C, 'B', 'S', '9', '3', 0xEA, 0x60, 0x99};
  LynxCartridge::check(file);
  LynxCartridge card;
  card.insert(file);
  REQUIRE(card.program().has_value());
  CHECK(card.program()->address == 0x0200);
  CHECK(card.program()->bytes == std::vector<std::uint8_t>{0xEA, 0x60});
}

TEST_CASE("Suzy: arithmetic", "[atari_lynx]") {
  Bench bench;
  SECTION("a product") {
    bench.word(0x52, 1234);
    bench.word(0x54, 5678);
    bench.rest(200);
    CHECK(bench.four(0x60) == 1234U * 5678U);
  }
  SECTION("with signs, added up") {
    bench.suzy.write(0x92, 0xC0);
    bench.word(0x6C, 0);
    bench.word(0x6E, 0);
    bench.word(0x52, 0x10000 - 100);
    bench.word(0x54, 321);
    bench.rest(200);
    CHECK(bench.four(0x60) == 0U - 32100U);
    CHECK(bench.four(0x6C) == 0U - 32100U);
  }
  SECTION("a division") {
    bench.word(0x56, 1000);
    bench.word(0x60, 0x3456);
    bench.word(0x62, 0x0012);
    bench.rest(8000);
    CHECK(bench.four(0x52) == 0x123456U / 1000U);
    CHECK(bench.four(0x6C) == 0x123456U % 1000U);
  }
}

TEST_CASE("Suzy: a sprite in the picture and in the collision buffer", "[atari_lynx]") {
  constexpr std::uint16_t kBlock = 0x1000;
  constexpr std::uint16_t kData = 0x1100;
  constexpr std::uint16_t kScreen = 0x2000;
  constexpr std::uint16_t kHits = 0x6000;
  constexpr std::uint8_t kDepot = 23;
  Bench bench;
  bench.word(0x08, kScreen);
  bench.word(0x0A, kHits);
  bench.word(0x24, kDepot);
  bench.suzy.write(0x83, 0xF3);
  // one bit a dot, literal, with its size; at 10, 4; twice as wide
  const std::array<std::uint8_t, 23> block = {0x04, 0x90, 0x05, 0x00, 0x00, 0x00, 0x11, 10, 0, 4, 0, 0x00,
                                              0x02, 0x00, 0x01, 0x07, 0,    0,    0,    0,  0, 0, 0};
  const std::array<std::uint8_t, 4> data = {3, 0xF0, 0, 0};
  std::ranges::copy(block, bench.ram.begin() + kBlock);
  std::ranges::copy(data, bench.ram.begin() + kData);
  bench.memory[kHits + 4 * 80 + 6] = 0x02; // another has been at dot 12
  bench.draw(kBlock);
  CHECK(bench.finished);
  CHECK_FALSE(bench.suzy.can_draw());
  for (std::size_t at = 5; at < 9; ++at) { // dots 10 to 17
    CHECK(bench.memory[kScreen + 4 * 80 + at] == 0x77);
    CHECK(bench.memory[kHits + 4 * 80 + at] == 0x55);
  }
  CHECK(bench.memory[kScreen + 3 * 80 + 5] == 0);
  CHECK(bench.memory[kScreen + 5 * 80 + 5] == 0);
  CHECK(bench.memory[kBlock + kDepot] == 2);
}

TEST_CASE("Mikey: a timer, one that counts its borrows, and their interrupts", "[atari_lynx]") {
  Bench bench;
  bench.mikey.write(0x04, 99); // timer 1: every 100 us
  bench.mikey.write(0x06, 99);
  bench.mikey.write(0x0C, 9);  // timer 3 counts it: every ms
  bench.mikey.write(0x0E, 9);
  bench.mikey.write(0x0D, 0x9F);
  bench.mikey.write(0x05, 0x18);
  bench.run(950);
  CHECK_FALSE(bench.mikey.interrupts());
  bench.run(150);
  CHECK(bench.mikey.interrupts());
  CHECK(bench.mikey.peek(Mikey::kIntrst) == 0x08);
  bench.mikey.write(Mikey::kIntrst, 0x08);
  CHECK_FALSE(bench.mikey.interrupts());
}

TEST_CASE("Mikey: the serial line hears itself", "[atari_lynx]") {
  constexpr std::uint8_t kSerctl = 0x8C;
  constexpr std::uint8_t kSerdat = 0x8D;
  constexpr std::uint8_t kReceived = 0x40;
  Bench bench;
  bench.mikey.write(0x10, 1); // 62500 baud
  bench.mikey.write(0x11, 0x18);
  bench.mikey.write(kSerctl, 0x1D);
  bench.mikey.write(kSerdat, 0xA5);
  bench.run(50);
  CHECK((bench.mikey.peek(kSerctl) & kReceived) == 0);
  bench.run(300);
  CHECK((bench.mikey.peek(kSerctl) & kReceived) != 0);
  CHECK(bench.mikey.read(kSerdat) == 0xA5);
  CHECK((bench.mikey.peek(kSerctl) & kReceived) == 0);
}

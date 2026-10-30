// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Am29F040B driven as software drives it: the unlock cycles and a command, then polling the status until it's
// done (DQ7 data polling, DQ6 toggling), as the EasyFlash's EasyAPI does.

#include "devices/nvram/am29f040/am29f040.h"

#include <catch2/catch_test_macros.hpp>

#include <vector>

using vitrine::devices::Am29f040;

namespace {

constexpr std::uint32_t kHz = 1'000'000;

void unlock(Am29f040& f) {
  f.write(0x555, 0xAA);
  f.write(0x2AA, 0x55);
}

// Ticks until DQ6 stops toggling (two reads alike), as software polls; the ticks it took.
std::uint32_t wait(Am29f040& f, std::uint32_t at, std::uint32_t limit = 20'000'000) {
  std::uint32_t ticks = 0;
  for (;;) {
    const auto a = f.read(at);
    const auto b = f.read(at);
    if (((a ^ b) & 0x40) == 0) {
      return ticks;
    }
    f.tick();
    if (++ticks > limit) {
      return ticks;
    }
  }
}

} // namespace

TEST_CASE("Am29F040: a byte programmed, polled by DQ7 and DQ6", "[am29f040]") {
  Am29f040 f(kHz);
  REQUIRE(f.reads_array());
  CHECK(f.read(0x12345) == 0xFF);
  unlock(f);
  f.write(0x555, 0xA0);
  f.write(0x12345, 0x5A);
  CHECK_FALSE(f.reads_array());
  // DQ7: the complement of the data's bit 7 while busy; DQ6 toggles
  const auto s1 = f.read(0x12345);
  const auto s2 = f.read(0x12345);
  CHECK((s1 & 0x80) == 0x80);  // 0x5A's bit 7 is 0
  CHECK(((s1 ^ s2) & 0x40) == 0x40);
  const auto took = wait(f, 0x12345);
  CHECK(took >= 6);
  CHECK(took <= 8);  // (7 us)
  REQUIRE(f.reads_array());
  CHECK(f.read(0x12345) == 0x5A);
  CHECK(f.written());
  CHECK(f.page_written(0x12345 >> 13));
  CHECK_FALSE(f.page_written(0));
}

TEST_CASE("Am29F040: programming only clears bits; asking for a 1 fails with DQ5 until reset", "[am29f040]") {
  Am29f040 f(kHz);
  unlock(f);
  f.write(0x555, 0xA0);
  f.write(0x100, 0x0F);
  wait(f, 0x100);
  REQUIRE(f.read(0x100) == 0x0F);
  unlock(f);
  f.write(0x555, 0xA0);
  f.write(0x100, 0xF0);  // (data in program mode, not the reset command)
  for (int i = 0; i < 20; ++i) {
    f.tick();
  }
  CHECK_FALSE(f.reads_array());
  CHECK((f.read(0x100) & 0x20) == 0x20);  // DQ5: exceeded timing
  f.write(0x000, 0xF0);
  REQUIRE(f.reads_array());
  CHECK(f.read(0x100) == 0x00);  // (what could be programmed was)
}

TEST_CASE("Am29F040: autoselect gives AMD and the Am29F040B", "[am29f040]") {
  Am29f040 f(kHz);
  unlock(f);
  f.write(0x555, 0x90);
  CHECK(f.read(0x000) == 0x01);
  CHECK(f.read(0x001) == 0xA4);
  CHECK(f.read(0x10002) == 0x00);  // the sector isn't protected
  f.write(0x000, 0xF0);
  CHECK(f.read(0x000) == 0xFF);
}

TEST_CASE("Am29F040: a sector erase, after its 50 us window, a second; the others kept", "[am29f040]") {
  Am29f040 f(kHz);
  std::vector<std::uint8_t> image(Am29f040::kSize, 0x00);
  f.load(image);
  unlock(f);
  f.write(0x555, 0x80);
  unlock(f);
  f.write(0x10000, 0x30);  // sector 1
  // the window: DQ3 0, more sectors may be added
  CHECK((f.read(0x10000) & 0x08) == 0);
  f.write(0x30000, 0x30);  // and sector 3
  for (int i = 0; i < 60; ++i) {
    f.tick();
  }
  CHECK((f.read(0x10000) & 0x08) == 0x08);  // erasing: DQ3 1
  const auto took = wait(f, 0x10000);
  CHECK(took > 1'900'000);  // (two sectors, a second each)
  CHECK(took < 2'100'000);
  REQUIRE(f.reads_array());
  CHECK(f.read(0x10000) == 0xFF);
  CHECK(f.read(0x1FFFF) == 0xFF);
  CHECK(f.read(0x30000) == 0xFF);
  CHECK(f.read(0x0FFFF) == 0x00);
  CHECK(f.read(0x20000) == 0x00);
}

TEST_CASE("Am29F040: a wrong unlock is ignored, and an erase is dropped by another command in its window",
          "[am29f040]") {
  Am29f040 f(kHz);
  f.write(0x555, 0xAA);
  f.write(0x2AB, 0x55);  // not 2AA
  f.write(0x555, 0xA0);
  f.write(0x200, 0x00);
  CHECK(f.read(0x200) == 0xFF);
  CHECK_FALSE(f.written());
  std::vector<std::uint8_t> image(Am29f040::kSize, 0x11);
  f.load(image);
  unlock(f);
  f.write(0x555, 0x80);
  unlock(f);
  f.write(0x00000, 0x30);
  f.write(0x00000, 0x55);  // not another 30
  for (int i = 0; i < 100; ++i) {
    f.tick();
  }
  CHECK(f.reads_array());
  CHECK(f.read(0x00000) == 0x11);
}

TEST_CASE("Am29F040: a state keeps the written pages and the command under way", "[am29f040]") {
  Am29f040 f(kHz);
  std::vector<std::uint8_t> image(Am29f040::kSize, 0x77);
  f.load(image);
  unlock(f);
  f.write(0x555, 0xA0);
  f.write(0x4000, 0x33);
  std::vector<std::byte> bytes;
  {
    auto w = vitrine::emu::StateArchive::writer(bytes);
    f.sync_state(w, "Flash");
  }
  Am29f040 g(kHz);
  g.load(image);
  unlock(g);  // (a command under way of its own, which the state replaces)
  {
    auto r = vitrine::emu::StateArchive::reader(bytes);
    g.sync_state(r, "Flash");
  }
  CHECK_FALSE(g.reads_array());  // still programming
  wait(g, 0x4000);
  CHECK(g.read(0x4000) == 0x33);
  CHECK(g.read(0x4001) == 0x77);
  CHECK(g.page_written(2));
}

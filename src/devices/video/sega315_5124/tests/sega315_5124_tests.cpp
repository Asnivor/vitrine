// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/sega315_5124/sega315_5124.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <initializer_list>

using vitrine::devices::Sega315Vdp;

namespace {

constexpr int kLine = Sega315Vdp::kLineDots;
constexpr std::uint8_t kFrameFlag = 0x80;
constexpr std::uint8_t kOverflowFlag = 0x40;
constexpr std::uint8_t kCollisionFlag = 0x20;

// The chip in Sega's mode, with an empty picture and no sprites.
struct Bench {
  Sega315Vdp vdp;
  std::int64_t now = 0;

  explicit Bench(Sega315Vdp::Model model = Sega315Vdp::Model::Sega315_5124, bool pal = false) : vdp(model, pal) {
    set(0, 0x04);
    set(1, 0x40);
    set(2, 0xFF);
    set(3, 0xFF);
    set(4, 0xFF);
    set(5, 0xFF);
    set(6, 0xFB);
    vram(0x3F00, {0xD0});
  }
  void set(int number, int value) {
    vdp.write_control(static_cast<std::uint8_t>(value), now);
    vdp.write_control(static_cast<std::uint8_t>(0x80 | number), now);
  }
  void address(int value) {
    vdp.write_control(static_cast<std::uint8_t>(value), now);
    vdp.write_control(static_cast<std::uint8_t>(value >> 8), now);
  }
  void vram(int place, std::initializer_list<int> bytes) {
    address(0x4000 | place);
    for (const int byte : bytes) {
      vdp.write_data(static_cast<std::uint8_t>(byte), now);
    }
  }
  void colour(int number, int value) {
    address(0xC000 | number);
    vdp.write_data(static_cast<std::uint8_t>(value), now);
  }
  // To a dot of a line of the picture, in this frame or the next.
  void go(int line, int dot) {
    const std::int64_t frame = static_cast<std::int64_t>(vdp.lines()) * kLine;
    std::int64_t target = now / frame * frame + static_cast<std::int64_t>(vdp.picture_start() + line) * kLine + dot;
    if (target < now) {
      target += frame;
    }
    now = target;
    vdp.run_to(now);
  }
  [[nodiscard]] std::uint32_t seen(int x, int y) const {
    const int row = y + vdp.picture_start() - Sega315Vdp::kFirstVisibleLine;
    return vdp.pixels()[row * Sega315Vdp::kVisibleWidth + Sega315Vdp::kLeftBorder + x] & 0xFFFFFF;
  }
};

} // namespace

TEST_CASE("Sega 315-5124: its memory, read a byte behind, and the colours", "[sega315]") {
  Bench bench;
  bench.vram(0x1234, {1, 2, 3});
  bench.address(0x1234);
  CHECK(bench.vdp.read_data(bench.now) == 1);
  CHECK(bench.vdp.read_data(bench.now) == 2);
  CHECK(bench.vdp.read_data(bench.now) == 3);
  bench.colour(17, 0x2A);
  CHECK(bench.vdp.colours()[17] == 0x2A);
}

TEST_CASE("Sega 315-5124: the frame's flag and the line counter interrupt", "[sega315]") {
  Bench bench;
  bench.set(10, 3);
  bench.go(0, 0);
  bench.go(200, 0); // the counter takes its new value outside the picture
  (void)bench.vdp.read_status(bench.now);
  bench.set(0, 0x14);
  bench.go(3, 20);
  CHECK_FALSE(bench.vdp.interrupt());
  bench.go(3, 30);
  CHECK(bench.vdp.interrupt());
  (void)bench.vdp.read_status(bench.now);
  CHECK_FALSE(bench.vdp.interrupt());
  bench.go(7, 30); // and every fourth line from there
  CHECK(bench.vdp.interrupt());

  bench.set(0, 0x04);
  bench.set(1, 0x60);
  (void)bench.vdp.read_status(bench.now);
  bench.go(193, 20);
  CHECK_FALSE(bench.vdp.interrupt());
  bench.go(193, 30);
  CHECK(bench.vdp.interrupt());
  CHECK(bench.vdp.read_line_counter(bench.now) == 193);
  CHECK((bench.vdp.read_status(bench.now) & kFrameFlag) != 0);
  CHECK_FALSE(bench.vdp.interrupt());
}

TEST_CASE("Sega 315-5124: tiles, turned both ways and scrolled", "[sega315]") {
  Bench bench;
  bench.colour(1, 0x03);             // red
  bench.colour(17, 0x0C);            // green
  bench.vram(0x20, {0x80, 0, 0, 0}); // tile 1: its first dot
  const auto shows = [&](int entry, int x, int y) {
    bench.vram(0x3800, {entry & 0xFF, entry >> 8});
    bench.go(192, 0);
    bench.go(192, 0 + kLine);
    bench.go(192, 0);
    return bench.seen(x, y);
  };
  const std::uint32_t red = shows(0x001, 0, 0);
  CHECK(red == 0xEE0000);
  CHECK(shows(0x201, 7, 0) == red);
  CHECK(shows(0x401, 0, 7) == red);
  CHECK(shows(0x801, 0, 0) == 0x00EE00);
  bench.set(8, 13);
  bench.set(9, 220); // of 224
  CHECK(shows(0x001, 13, 4) == red);
}

TEST_CASE("Sega 315-5124: eight sprites on a line, behind and in front", "[sega315]") {
  Bench bench;
  bench.colour(1, 0x03);
  bench.colour(17, 0x0C);
  bench.vram(0x20, {0xFF, 0, 0, 0, 0xFF, 0, 0, 0, 0xFF, 0, 0, 0});
  bench.vram(0x3F00, {9, 9, 9, 9, 9, 9, 9, 9, 0xD0});
  bench.vram(0x3F80, {0, 1, 20, 1, 40, 1, 60, 1, 80, 1, 100, 1, 120, 1, 140, 1, 160, 1});
  bench.go(200, 0); // after the frame's flag, which no overflow gets past until it is read
  (void)bench.vdp.read_status(bench.now);
  bench.go(100, 0);
  CHECK((bench.vdp.read_status(bench.now) & (kOverflowFlag | kCollisionFlag)) == 0);
  CHECK(bench.seen(141, 10) == 0x00EE00);
  CHECK(bench.seen(141, 13) == 0);

  bench.vram(0x3F08, {9, 0xD0});
  bench.vram(0x3F8E, {124, 1});            // the eighth over the seventh
  bench.vram(0x3800 + 64 + 30, {1, 0x10}); // a tile in front of the seventh's place
  bench.go(200, 0);                        // after the frame's flag, which no overflow gets past until it is read
  (void)bench.vdp.read_status(bench.now);
  bench.go(100, 0);
  const std::uint8_t status = bench.vdp.read_status(bench.now);
  CHECK((status & kOverflowFlag) != 0);
  CHECK((status & kCollisionFlag) != 0);
  CHECK(bench.seen(161, 10) == 0); // the ninth
  CHECK(bench.seen(121, 10) == 0xEE0000);
}

TEST_CASE("Sega 315-5246: pictures of 224 and 240 lines", "[sega315]") {
  Bench bench(Sega315Vdp::Model::Sega315_5246, true);
  bench.set(0, 0x06);
  bench.set(1, 0x50);
  CHECK(bench.vdp.picture_lines() == 224);
  bench.set(1, 0x48);
  CHECK(bench.vdp.picture_lines() == 240);
  Bench old;
  old.set(0, 0x06);
  old.set(1, 0x50);
  CHECK(old.vdp.picture_lines() == 192);
}

TEST_CASE("Sega 315-5377: colours of twelve bits, taken with their second byte", "[sega315]") {
  Bench bench(Sega315Vdp::Model::Sega315_5377);
  bench.set(7, 0);
  bench.address(0xC000 | 32); // the border's
  bench.vdp.write_data(0x5A, bench.now);
  bench.go(-5, 100);
  CHECK(bench.seen(20, -5) == 0x000000);
  bench.vdp.write_data(0x0C, bench.now);
  bench.go(-4, 300);
  CHECK(bench.seen(20, -4) == 0xAA55CC);
  bench.vdp.set_master_system(true); // six bits of one byte then
  bench.colour(16, 0x03);
  bench.go(-3, 300);
  CHECK(bench.seen(20, -3) == 0xCC0000);
}

TEST_CASE("Sega 315-5124: the counter across stands where a pin stopped it", "[sega315]") {
  Bench bench;
  bench.go(50, 100);
  bench.vdp.latch_dot_counter(bench.now);
  const int first = bench.vdp.read_dot_counter();
  bench.go(50, 120);
  CHECK(bench.vdp.read_dot_counter() == first);
  bench.vdp.latch_dot_counter(bench.now);
  CHECK(bench.vdp.read_dot_counter() == first + 10);
}

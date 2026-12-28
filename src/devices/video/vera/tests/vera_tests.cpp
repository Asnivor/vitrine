// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/sd_card/sd_card.h"
#include "devices/video/vera/vera.h"

#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <vector>

namespace {

using vitrine::devices::SdCard;
using vitrine::devices::Vera;
using vitrine::emu::StateArchive;

constexpr std::int64_t kFrameDots = std::int64_t{Vera::kLineDots} * Vera::kLines;

struct Board {
  SdCard card;
  Vera vera{card};
  std::int64_t now = 0;

  void run(std::int64_t dots) {
    now += dots;
    vera.run_to(now);
  }
  void address(int port, std::uint32_t to, int step) {
    vera.write(5, static_cast<std::uint8_t>((vera.peek(5) & 0x7E) | port));
    vera.write(0, static_cast<std::uint8_t>(to & 0xFF));
    vera.write(1, static_cast<std::uint8_t>((to >> 8) & 0xFF));
    vera.write(2, static_cast<std::uint8_t>((to >> 16) | static_cast<std::uint32_t>(step << 4)));
  }
  void put(std::uint32_t to, std::initializer_list<int> bytes) {
    address(0, to, 1);
    for (const int byte : bytes) {
      vera.write(3, static_cast<std::uint8_t>(byte));
    }
  }
  // $9F29 to $9F2C for a DCSEL.
  void composer(int select, int index, int value) {
    vera.write(5, static_cast<std::uint8_t>(select << 1));
    vera.write(9 + index, static_cast<std::uint8_t>(value));
  }
  [[nodiscard]] std::uint32_t pixel(int x, int y) const {
    return vera.pixels()[static_cast<std::size_t>(y) * Vera::kWidth + static_cast<std::size_t>(x)];
  }
};

constexpr std::uint32_t kBlack = 0xFF000000;
constexpr std::uint32_t kWhite = 0xFFFFFFFF;
constexpr std::uint32_t kRed = 0xFF880000;

} // namespace

TEST_CASE("VERA: two data ports with their own steps", "[x16]") {
  Board board;
  board.put(0x01000, {1, 2, 3, 4, 5});
  board.address(1, 0x01000, 2);
  CHECK(board.vera.read(4) == 1);
  CHECK(board.vera.read(4) == 3);
  CHECK(board.vera.read(4) == 5);
  board.address(1, 0x01004, 0);
  board.vera.write(2, 0x18); // one back each time
  CHECK(board.vera.read(4) == 5);
  CHECK(board.vera.read(4) == 4);
  board.vera.write(5, 0x3F << 1);
  CHECK(board.vera.read(9) == 'V');
}

TEST_CASE("VERA: its interrupts come at their lines", "[x16]") {
  Board board;
  board.vera.write(8, 100);
  board.vera.write(6, 0x03);
  board.run(std::int64_t{Vera::kLineDots} * 100 - 1);
  CHECK_FALSE(board.vera.interrupt());
  board.run(1);
  CHECK(board.vera.interrupt());
  CHECK((board.vera.read(7) & 3) == 2);
  board.vera.write(7, 2);
  CHECK_FALSE(board.vera.interrupt());
  board.run(std::int64_t{Vera::kLineDots} * 380);
  CHECK((board.vera.read(7) & 3) == 1);
  CHECK_FALSE(board.vera.take_frame_end());
  board.run(std::int64_t{Vera::kLineDots} * 45);
  CHECK(board.vera.take_frame_end());
  CHECK_FALSE(board.vera.take_frame_end());
}

TEST_CASE("VERA: text, a sprite over it, and their meeting", "[x16]") {
  Board board;
  board.put(0x00000, {1, 0x21});            // character 1, white on red
  board.put(0x1F000 + 8, {0x80, 0x01});     // two lines of it
  board.put(0x04000, {0x11, 0x11, 0x11, 0x11});
  // Two sprites of 8 by 8 with 4-bit pixels at 100, 0 and 104, 0, in front, with the same collision mask
  board.put(0x1FC00, {0x00, 0x02, 100, 0, 0, 0, 0x1C, 0x00, 0x00, 0x02, 104, 0, 0, 0, 0x1C, 0x00});
  board.vera.write(0x0D, 0x00); // layer 0: text of 32 by 32
  board.vera.write(0x0E, 0x00);
  board.vera.write(0x0F, 0xF8); // the characters at $1F000
  board.composer(0, 0, 0x51);   // VGA, layer 0 and sprites
  board.vera.write(6, 0x04);
  board.run(kFrameDots * 2 - 1);
  CHECK(board.pixel(0, 0) == kWhite);
  CHECK(board.pixel(1, 0) == kRed);
  CHECK(board.pixel(7, 1) == kWhite);
  CHECK(board.pixel(0, 2) == kRed);
  CHECK(board.pixel(100, 0) == kWhite);
  CHECK(board.pixel(107, 0) == kWhite);
  CHECK(board.pixel(100, 1) == kBlack);
  CHECK((board.vera.read(7) & 0xF4) == 0x14);

  std::vector<std::byte> state;
  auto writer = StateArchive::writer(state);
  board.vera.sync_state(writer);
  Board other;
  auto reader = StateArchive::reader(state);
  other.vera.sync_state(reader);
  other.now = board.now;
  board.run(kFrameDots);
  other.run(kFrameDots);
  bool same = true;
  for (int index = 0; index < Vera::kWidth * Vera::kHeight; ++index) {
    same = same && board.vera.pixels()[index] == other.vera.pixels()[index];
  }
  CHECK(same);
}

TEST_CASE("VERA: samples run out", "[x16]") {
  Board board;
  board.vera.write(0x1B, 0x8F);
  CHECK((board.vera.read(0x1B) & 0xC0) == 0x40);
  for (int index = 0; index < 1100; ++index) {
    board.vera.write(0x1D, 0x40);
  }
  board.vera.write(6, 0x08);
  CHECK_FALSE(board.vera.interrupt());
  board.vera.write(0x1C, 128); // a sample every 512 dots
  board.run(512 * 70);
  CHECK_FALSE(board.vera.interrupt());
  board.run(512 * 10);
  CHECK(board.vera.interrupt());
}

TEST_CASE("VERA: FX fills four bytes from its cache and multiplies", "[x16]") {
  Board board;
  for (int index = 0; index < 4; ++index) {
    board.composer(6, index, 0x10 + index);
  }
  board.composer(2, 0, 0x40); // writes come from the cache
  board.address(0, 0x02000, 3);
  board.vera.write(3, 0x00);
  board.vera.write(3, 0x03); // but for the first byte
  CHECK(board.vera.memory()[0x2003] == 0x13);
  CHECK(board.vera.memory()[0x2004] == 0x00);
  CHECK(board.vera.memory()[0x2005] == 0x11);

  // 300 * -7
  board.composer(6, 0, 300 & 0xFF);
  board.composer(6, 1, 300 >> 8);
  board.composer(6, 2, 0xF9);
  board.composer(6, 3, 0xFF);
  board.composer(2, 3, 0x90); // the multiplier on, its sum cleared
  board.address(0, 0x03000, 1);
  board.vera.write(3, 0x00);
  const auto memory = board.vera.memory();
  const std::uint32_t result = memory[0x3000] | (static_cast<std::uint32_t>(memory[0x3001]) << 8) |
                               (static_cast<std::uint32_t>(memory[0x3002]) << 16) |
                               (static_cast<std::uint32_t>(memory[0x3003]) << 24);
  CHECK(static_cast<std::int32_t>(result) == -2100);
}

TEST_CASE("VERA: line compare includes bit eight and is separately acknowledged", "[x16]") {
  Board board;
  board.vera.write(8, 0);
  board.vera.write(6, 0x82); // line compare bit 8 and line-match enable
  board.vera.write(8, 0);
  board.vera.write(6, 0x82);
  board.vera.write(8, 0); // keep the low part at zero
  board.vera.write(6, 0x82 | 0x80);
  // $9F06 combines bit 8 of the compare with bit 8 of the current line.
  CHECK((board.vera.peek(6) & 0xC0) == 0x80);
  board.run(Vera::kLineDots * 256 - 1);
  CHECK_FALSE(board.vera.interrupt());
  board.run(1);
  CHECK(board.vera.interrupt());
  CHECK((board.vera.read(7) & 3) == 2);
  board.vera.write(7, 2);
  CHECK_FALSE(board.vera.interrupt());
}

TEST_CASE("VERA: its sample queue becomes full and reset makes it empty", "[x16]") {
  Board board;
  for (int index = 0; index < 4095; ++index) {
    board.vera.write(0x1D, 0x55);
  }
  // The queue holds 4095 bytes. Writing one more must not change its count.
  CHECK((board.vera.read(0x1B) & 0xC0) == 0x80);
  board.vera.write(0x1D, 0xAA);
  CHECK((board.vera.read(0x1B) & 0xC0) == 0x80);
  board.vera.write(0x1B, 0x80);
  CHECK((board.vera.read(0x1B) & 0xC0) == 0x40);
}

TEST_CASE("VERA: the SPI control reports select and transfer busy", "[x16]") {
  Board board;
  board.vera.write(0x1F, 1);
  CHECK((board.vera.peek(0x1F) & 1) == 1);
  board.vera.write(0x1E, 0xA5);
  // Fast SPI exchanges take 20 dot clocks and set the busy bit.
  CHECK((board.vera.peek(0x1F) & 0x80) == 0x80);
  board.run(19);
  CHECK((board.vera.peek(0x1F) & 0x80) == 0x80);
  board.run(1);
  CHECK((board.vera.peek(0x1F) & 0x80) == 0);
}

TEST_CASE("VERA: a saved sample queue continues the same fill afterwards", "[x16]") {
  Board board;
  for (int index = 0; index < 200; ++index) {
    board.vera.write(0x1D, 0x20);
  }
  std::vector<std::byte> state;
  auto writer = StateArchive::writer(state);
  board.vera.sync_state(writer);
  Board other;
  auto reader = StateArchive::reader(state);
  other.vera.sync_state(reader);
  for (int index = 0; index < 200; ++index) {
    board.vera.write(0x1D, 0x30);
    other.vera.write(0x1D, 0x30);
  }
  CHECK(board.vera.read(0x1B) == other.vera.read(0x1B));
  CHECK_FALSE((board.vera.peek(0x1B) & 0xC0) == 0x80);
  CHECK_FALSE((board.vera.peek(0x1B) & 0xC0) == 0x40);
}

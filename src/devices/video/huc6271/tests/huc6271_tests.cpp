// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/huc6271/huc6271.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

using vitrine::devices::HuC6271;

namespace {

struct Bench {
  HuC6271 chip;
  std::vector<std::uint16_t> bank = std::vector<std::uint16_t>(0x40000);
  std::size_t end = 0;
  HuC6271::Stream stream{std::span<const std::uint16_t>(bank)};
  HuC6271::Line line{};

  Bench() {
    chip.reset();
    control(1);
  }
  void control(int value) {
    chip.write(4, static_cast<std::uint16_t>(value), 0xFFFF);
    chip.hsync();
  }
  void put(int byte) {
    bank[end / 2] = static_cast<std::uint16_t>(bank[end / 2] | byte << (end % 2 * 8));
    ++end;
  }
  // Ones and noughts, with ones up to a whole byte; an FFh has a nought after it.
  int put_bits(std::string_view bits) {
    int size = 0;
    for (std::size_t at = 0; at < bits.size(); at += 8) {
      int byte = 0;
      for (std::size_t bit = at; bit < at + 8; ++bit) {
        byte = byte << 1 | (bit < bits.size() && bits[bit] == '0' ? 0 : 1);
      }
      put(byte);
      ++size;
      if (byte == 0xFF) {
        put(0);
        ++size;
      }
    }
    return size;
  }
  HuC6271::Format show() {
    chip.decode_block(true, stream);
    chip.swap_buffers();
    return chip.fetch_line(line);
  }
};

} // namespace

TEST_CASE("HuC6271: runs of one colour, short and long", "[huc6271][pcfx]") {
  Bench bench;
  for (const int byte : {0x00, 0xFF, 0xF0, 0x00, 0x07, 0x35, 0x40, 0xFF, 0x00, 0x52}) { // 5 of 3, 256 of 4, 2 of 5
    bench.put(byte);
  }
  REQUIRE(bench.show() == HuC6271::Format::Palette);
  CHECK(bench.line[0] == 3);
  CHECK(bench.line[4] == 3);
  CHECK(bench.line[5] == 4);
  CHECK(bench.line[255] == 4);
  bench.chip.fetch_line(bench.line);
  CHECK(bench.line[4] == 4);
  CHECK(bench.line[5] == 5);
  CHECK(bench.line[6] == 5);
  CHECK(bench.line[7] == 0);
}

TEST_CASE("HuC6271: the picture moves sideways, round and round or not", "[huc6271][pcfx]") {
  Bench bench;
  for (const int byte : {0xFF, 0xF0, 0x00, 0x04, 0x21, 0x31}) {
    bench.put(byte);
  }
  bench.control(1);
  bench.chip.write(0, 0xFF, 0xFFFF);
  bench.chip.decode_block(true, bench.stream);
  bench.chip.swap_buffers();
  bench.chip.fetch_line(bench.line);
  CHECK(bench.line[1] == 0);
  bench.control(3);
  bench.chip.swap_buffers();
  bench.chip.swap_buffers();
  bench.chip.fetch_line(bench.line);
  CHECK(bench.line[1] == 2);
  CHECK(bench.line[2] == 3);
}

TEST_CASE("HuC6271: a picture of one grey, by its averages alone", "[huc6271][pcfx]") {
  // Each block: Y's change, and no more coefficients (11111, for U and V too).
  Bench bench;
  std::vector<char> bits;
  const auto add = [&bits](std::string_view more) { bits.insert(bits.end(), more.begin(), more.end()); };
  for (int block = 0; block < 16; ++block) {
    add(block == 0 ? "010"
                     "100"
                   : "000"); // 3 bits: +4, once
    add("11111");
    for (int part = 1; part < 4; ++part) {
      add("00011111");
    }
    for (int part = 0; part < 2; ++part) {
      add("0011111");
    }
  }
  bench.put(0xFF);
  bench.put(0xFF);
  const std::size_t size_at = bench.end;
  bench.put(0);
  bench.put(0);
  for (int step = 0; step < 128; ++step) {
    bench.put(16);
  }
  const int size = 2 + 128 + bench.put_bits({bits.data(), bits.size()});
  bench.bank[size_at / 2] = static_cast<std::uint16_t>(size >> 8 | (size & 0xFF) << 8);
  REQUIRE(bench.show() == HuC6271::Format::Yuv);
  // 4 steps of 16, of which an average counts half
  CHECK(std::ranges::all_of(bench.line, [](std::uint32_t dot) { return dot == 0xA08080; }));
}

TEST_CASE("HuC6271: without a picture in the stream nothing is shown", "[huc6271][pcfx]") {
  Bench bench;
  CHECK(bench.show() == HuC6271::Format::Palette);
  CHECK(std::ranges::all_of(bench.line, [](std::uint32_t dot) { return dot == 0; }));
  bench.control(0);
  CHECK(bench.chip.fetch_line(bench.line) == HuC6271::Format::None);
}

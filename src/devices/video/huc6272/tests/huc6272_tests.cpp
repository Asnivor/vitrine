// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/optical/cd_image/cd_image.h"
#include "devices/video/huc6272/huc6272.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <vector>

using vitrine::devices::HuC6271;
using vitrine::devices::HuC6272;
using vitrine::devices::NecCdFx;

namespace {

constexpr std::int64_t kSecond = 21'477'272;

struct Bench {
  std::vector<std::uint8_t> bytes = std::vector<std::uint8_t>(8 * 2048);
  vitrine::devices::optical::CdImage disc;
  NecCdFx drive{kSecond};
  std::unique_ptr<HuC6272> chip = std::make_unique<HuC6272>(drive);
  std::int64_t clock = 0;

  Bench() {
    for (std::size_t at = 0; at < bytes.size(); ++at) {
      bytes[at] = static_cast<std::uint8_t>(at * 7 + at / 2048);
    }
    disc = vitrine::devices::optical::CdImage::from_iso(bytes);
    drive.power_on();
    chip->reset();
  }
  void set(unsigned index, std::uint32_t value) {
    chip->write(0, static_cast<std::uint16_t>(index), 0xFFFF, clock);
    chip->write(4, static_cast<std::uint16_t>(value & 0xFFFF), 0xFFFF, clock);
    chip->write(6, static_cast<std::uint16_t>(value >> 16), 0xFFFF, clock);
  }
  std::uint32_t get(unsigned index) {
    chip->write(0, static_cast<std::uint16_t>(index), 0xFFFF, clock);
    const std::uint32_t low = chip->read(4, clock);
    return low | std::uint32_t{chip->read(6, clock)} << 16;
  }
  // Until the drive has news, and the chip has seen them.
  bool wait() {
    if (drive.next_event() > clock + kSecond) {
      return false;
    }
    clock = std::max(clock, drive.next_event());
    drive.run_to(clock);
    chip->serve_bus(clock);
    return true;
  }
  [[nodiscard]] unsigned lines() { return chip->read(2, clock) & 0xFFU; }
  void request() {
    for (int round = 0; (lines() & 0x20) == 0; ++round) {
      REQUIRE(round < 1000);
      REQUIRE(wait());
    }
  }
  void command(std::initializer_list<int> parts) {
    set(0, 1U << NecCdFx::kId);
    set(1, 0x05);
    REQUIRE((lines() & 0x40) != 0);
    set(1, 0x01);
    for (const int part : parts) {
      request();
      CHECK((lines() & 0x1C) == 0x08);
      set(0, static_cast<std::uint32_t>(part));
      set(1, 0x11);
      set(1, 0x01);
    }
    set(1, 0);
  }
  unsigned take() {
    request();
    const unsigned value = get(0) & 0xFF;
    set(1, 0x10);
    set(1, 0);
    return value;
  }
  // The status, after which the bus is free.
  unsigned finish() {
    const unsigned status = take();
    CHECK(take() == 0);
    CHECK((lines() & 0x40) == 0);
    return status;
  }
  // A program that fetches for one layer, from either half.
  void program(std::initializer_list<int> steps) {
    set(0x13, 0);
    for (int index = 0; index < 16; ++index) {
      set(0x14, index < static_cast<int>(steps.size()) ? static_cast<std::uint32_t>(steps.begin()[index]) : 0x100U);
    }
    set(0x15, 1);
  }
};

} // namespace

TEST_CASE("HuC6272: its memory by an address that steps, round in half a bank", "[huc6272][pcfx]") {
  Bench bench;
  bench.set(0x0D, 1U << 31 | 2U << 18 | 0x1FFFE);
  bench.chip->write(0, 0x0E, 0xFFFF, 0);
  bench.chip->write(4, 0x1111, 0xFFFF, 0);
  bench.chip->write(4, 0x2222, 0xFFFF, 0);
  CHECK(bench.chip->memory()[HuC6272::kBankWords + 0x1FFFE] == 0x1111);
  CHECK(bench.chip->memory()[HuC6272::kBankWords] == 0x2222);
  bench.set(0x0C, 1U << 31 | 0x3FEU << 18); // and two back
  bench.chip->write(0, 0x0E, 0xFFFF, 0);
  CHECK(bench.chip->read(4, 0) == 0x2222);
  CHECK(bench.chip->read(4, 0) == 0x1111);
}

TEST_CASE("HuC6272: the drive's bytes by hand, and a sector by itself", "[huc6272][pcfx]") {
  Bench bench;
  bench.drive.set_disc(&bench.disc, false);
  bench.command({0, 0, 0, 0, 0, 0});
  CHECK(bench.finish() == 2); // a new disc
  bench.command({0x03, 0, 0, 0, 3, 0});
  CHECK(bench.take() == 0x70);
  CHECK(bench.take() == 0);
  CHECK(bench.take() == 6);
  CHECK(bench.finish() == 0);

  bench.command({0x08, 0, 0, 2, 1, 0});
  bench.set(0x09, 0x100);
  bench.set(0x0A, 2048);
  bench.set(0x0B, 3);
  bench.set(0x02, 2);
  bench.set(0x03, NecCdFx::kDataIn);
  bench.set(0x07, 0);
  for (int round = 0; (bench.chip->read(0, bench.clock) & 0x2000) == 0; ++round) {
    REQUIRE(round < 10'000);
    REQUIRE(bench.wait());
  }
  CHECK(bench.chip->interrupt());
  CHECK((bench.get(0x0B) & 1) == 1);
  for (std::size_t at = 0; at < 1024; ++at) {
    const std::size_t from = 2 * 2048 + 2 * at;
    REQUIRE(bench.chip->memory()[0x100 + at] == (bench.bytes[from] | bench.bytes[from + 1] << 8));
  }
  bench.set(0x02, 0);
  CHECK(bench.finish() == 0);
  CHECK_FALSE(bench.chip->interrupt());
}

TEST_CASE("HuC6272: a bitmap of 16 colours, only as far as its program fetches it", "[huc6272][pcfx]") {
  Bench bench;
  auto memory = bench.chip->memory();
  memory[0] = 0x1234;
  memory[1] = 0x5670;
  bench.set(0x10, 0x0002);
  bench.set(0x12, 1);
  bench.set(0x2C, 0x55); // 32 by 32
  HuC6272::Line line{};
  bench.program({0x00, 0x01});
  bench.chip->draw(0, line);
  CHECK(line[0] == (1U << 28 | 1));
  CHECK(line[4] == (1U << 28 | 5));
  CHECK(line[7] == 0);
  bench.program({0x00});
  bench.chip->draw(0, line);
  CHECK(line[3] == (1U << 28 | 4));
  CHECK(line[4] == 0);
  bench.program({0x00, 0x01});
  bench.set(0x30, 0x7FF); // one to the right
  bench.chip->draw(0, line);
  CHECK(line[0] == 0);
  CHECK(line[1] == (1U << 28 | 1));
}

TEST_CASE("HuC6272: characters of four colours by a map, and which layer is before which", "[huc6272][pcfx]") {
  Bench bench;
  auto memory = bench.chip->memory();
  memory[0] = 0x2001;       // the second layer's map: character 1 with the colours from 8 on
  memory[0x400 + 8] = 0xE4; // the right half of its first line: 3, 2, 1, 0
  memory[0x800] = 0x5555;   // the first layer's bitmap, all 5
  memory[0x801] = 0x5555;
  bench.set(0x10, 0x0092);
  bench.set(0x21, 2);
  bench.set(0x24, 0);
  bench.set(0x25, 1);
  bench.set(0x2C, 0x55);
  bench.set(0x2D, 0x55);
  bench.program({0x00, 0x01, 0x50, 0x48});
  HuC6272::Line line{};
  bench.set(0x12, 1 | 2 << 3);
  bench.chip->draw(0, line);
  CHECK(line[3] == (1U << 28 | 5));
  CHECK(line[4] == (2U << 28 | 11));
  CHECK(line[6] == (2U << 28 | 9));
  CHECK(line[7] == (1U << 28 | 5));
  bench.set(0x12, 2 | 1 << 3);
  bench.chip->draw(0, line);
  CHECK(line[4] == (1U << 28 | 5));
}

TEST_CASE("HuC6272: the first layer turned by a quarter", "[huc6272][pcfx]") {
  Bench bench;
  auto memory = bench.chip->memory();
  for (std::size_t y = 0; y < 8; ++y) { // 8 by 8 dots with a colour each
    for (std::size_t x = 0; x < 8; ++x) {
      memory[y * 8 + x] = static_cast<std::uint16_t>(0x1000 + y * 0x1000 + x);
    }
  }
  bench.set(0x10, 0x0004);
  bench.set(0x12, 0x1001);
  bench.set(0x2C, 0x33);
  bench.set(0x3A, 0x100); // down by a line for each dot to the right
  bench.set(0x39, 0x100);
  bench.program({0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27});
  HuC6272::Line line{};
  bench.chip->draw(2, line);
  CHECK(line[0] == (1U << 28 | HuC6272::kDirect | 0x100020));
  CHECK(line[3] == (1U << 28 | HuC6272::kDirect | 0x400020));
  CHECK(line[8] == 0);
}

TEST_CASE("HuC6272: samples, their end and their middle", "[huc6272][pcfx]") {
  Bench bench;
  auto memory = bench.chip->memory();
  for (std::size_t at = 0; at < 0x80; ++at) {
    memory[0x100 + at] = 0x4321;
  }
  bench.set(0x58, 1);
  bench.set(0x59, 0x17F);
  bench.set(0x5A, 0x140 / 64);
  bench.set(0x51, 6);
  bench.set(0x50, 1);
  CHECK(bench.chip->sample()[0] == 1);
  CHECK(bench.chip->sample()[0] == 2);
  CHECK(bench.chip->sample()[1] == -1);
  int middle = 0, end = 0;
  for (int step = 4; step <= 0x80 * 4 + 8; ++step) {
    const int code = bench.chip->sample()[0];
    if (bench.chip->interrupt()) {
      const auto why = bench.get(0x53) & 3;
      (why == 2 ? middle : end) = step;
      CHECK_FALSE(bench.chip->interrupt());
    }
    if (step > 0x80 * 4) {
      CHECK(code == -1);
    }
  }
  CHECK(middle == 0x3F * 4 + 1);
  CHECK(end == 0x7F * 4 + 1);
}

TEST_CASE("HuC6272: a line's interrupt goes when it is read", "[huc6272][pcfx]") {
  Bench bench;
  HuC6271 rainbow;
  rainbow.reset();
  HuC6271::Line dots{};
  bench.set(0x44, 30);
  bench.set(0x40, 2);
  bench.chip->begin_line(29, rainbow, dots);
  CHECK_FALSE(bench.chip->interrupt());
  bench.chip->begin_line(30, rainbow, dots);
  CHECK(bench.chip->interrupt());
  CHECK((bench.chip->read(0, 0) & 0x800) != 0);
  CHECK_FALSE(bench.chip->interrupt());
}

TEST_CASE("HuC6272: a register chosen with the status bits above it is the same one", "[pcfx]") {
  Bench bench;
  bench.set(0x0D, 1U << 18); // the writer from 0, a word at a time
  bench.chip->write(0, 0x040E, 0xFFFF, bench.clock);
  bench.chip->write(4, 0x1234, 0xFFFF, bench.clock);
  CHECK(bench.chip->read(0, bench.clock) == 0x000E);
  bench.set(0x0C, 1U << 18);
  CHECK((bench.get(0x0E) & 0xFFFF) == 0x1234);
}

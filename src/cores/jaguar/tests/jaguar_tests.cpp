// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Jaguar's chips on their own, and the console with its own ROM and cartridges (local). Its test ROM is in
// tests/roms/jaguar.

#include "cores/jaguar/board.h"
#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

using namespace vitrine;
using cores::jaguar::Board;
using cores::jaguar::Memory;
using cores::testing::TestMachine;

namespace {

const std::filesystem::path kCartridges = cores::testing::kLocalData / "consoles/jaguar/unpacked";

constexpr std::uint32_t kBlitter = 0xF02200;
constexpr std::uint32_t kPicture = 0x4000;
constexpr std::uint32_t kPhrases = 4U << 3 | 24U << 9; // 16 bits a pixel, 64 pixels a row, a phrase at a time
constexpr std::uint32_t kPixels = kPhrases | 1U << 16;

struct Bench {
  std::unique_ptr<Board> board = std::make_unique<Board>(true);
  std::int64_t time = 0;

  Bench() {
    board->power_on();
    board->host_write(0xF00000, 0x1861, 0);
    board->host_write(0xF00002, 0x35CC, 0);
  }
  void put(std::uint32_t address, std::uint32_t value) {
    board->host_write(address, static_cast<std::uint16_t>(value >> 16), time);
    board->host_write(address + 2, static_cast<std::uint16_t>(value & 0xFFFF), time);
  }
  void blit(std::uint32_t offset, std::uint32_t value) { put(kBlitter + offset, value); }
  // Until the blitter says that it has finished.
  int run() {
    int slices = 0;
    do {
      time = board->begin_slice(time);
      board->run_rest();
      REQUIRE(++slices < 10'000);
    } while (!idle());
    return slices;
  }
  bool idle() {
    (void)board->host_read(kBlitter + 0x38, time);
    return (board->host_read(kBlitter + 0x3A, time) & 1) != 0;
  }
  [[nodiscard]] int pixel(unsigned x, unsigned y) const {
    return board->memory().read<std::uint16_t>(kPicture + (y * 64 + x) * 2);
  }
  // `columns` by `rows` from 3, 2 on.
  void target(std::uint32_t flags, std::uint32_t columns, std::uint32_t rows) {
    blit(0x00, kPicture);
    blit(0x04, flags);
    blit(0x0C, 2U << 16 | 3);
    blit(0x10, 1U << 16 | ((0U - columns) & 0xFFFF));
    blit(0x3C, rows << 16 | columns);
  }
};

} // namespace

TEST_CASE("Jaguar: the blitter fills a rectangle, by pixels and by phrases", "[jaguar]") {
  for (const std::uint32_t flags : {kPixels, kPhrases}) {
    Bench bench;
    bench.target(flags, 10, 3);
    if (flags == kPhrases)
      bench.blit(0x10, 1U << 16 | ((0U - 13U) & 0xFFFF)); // it stands at a phrase's beginning after a row, at 16
    bench.blit(0x68, 0x12341234);
    bench.blit(0x6C, 0x12341234);
    bench.blit(0x38, 1U << 16 | 1U << 9);
    bench.run();
    CHECK(bench.pixel(2, 2) == 0);
    CHECK(bench.pixel(3, 2) == 0x1234);
    CHECK(bench.pixel(12, 2) == 0x1234);
    CHECK(bench.pixel(13, 2) == 0);
    CHECK(bench.pixel(3, 3) == 0x1234);
    CHECK(bench.pixel(12, 4) == 0x1234);
    CHECK(bench.pixel(3, 5) == 0);
  }
}

TEST_CASE("Jaguar: the blitter shades a row", "[jaguar]") {
  Bench bench;
  bench.target(kPhrases, 8, 1);
  bench.blit(0x0C, 0);
  bench.blit(0x68, 0x88008800);
  bench.blit(0x6C, 0x88008800);
  for (std::uint32_t i = 0; i < 4; ++i)
    bench.blit(0x7C + 4 * i, (0x10 + i) << 16);
  bench.blit(0x70, 4U << 16);
  bench.blit(0x38, 1U << 16 | 1U << 12);
  bench.run();
  for (unsigned x = 0; x < 8; ++x)
    CHECK(bench.pixel(x, 0) == static_cast<int>(0x8810 + x));
}

TEST_CASE("Jaguar: a phrase at a time costs the bus less than pixels", "[jaguar]") {
  std::array<int, 2> slices{};
  for (std::size_t kind = 0; kind < slices.size(); ++kind) {
    Bench bench;
    bench.target(kind == 0 ? kPixels : kPhrases, 48, 40);
    bench.blit(0x38, 1U << 16 | 1U << 9);
    slices[kind] = bench.run();
  }
  CHECK(slices[1] * 2 < slices[0]);
}

TEST_CASE("Jaguar: a long register is written with its second half", "[jaguar]") {
  Bench bench;
  bench.board->host_write(0xF03000, 0x1234, 0);
  CHECK(bench.board->gpu().read_ram(0xF03000) == 0);
  bench.board->host_write(0xF03002, 0x5678, 0);
  CHECK(bench.board->gpu().read_ram(0xF03000) == 0x12345678);
  CHECK(bench.board->host_read(0xF03000, 0) == 0x1234);
  CHECK(bench.board->host_read(0xF03002, 0) == 0x5678);
  CHECK(bench.board->peek(0xF03001) == 0x34);
}

TEST_CASE("Jaguar: the DRAM is there twice, and the boot ROM leaves address 0", "[jaguar]") {
  auto board = std::make_unique<Board>(false);
  board->memory().boot()[4] = 0xAB;
  board->power_on();
  CHECK(board->host_read(4, 0) == 0xAB00);
  board->host_write(0xF00000, 0x1861, 0);
  CHECK(board->host_read(4, 0) == 0);
  board->host_write(0x200004, 0x7777, 0);
  CHECK(board->host_read(4, 0) == 0x7777);
}

TEST_CASE("Jaguar: a line begins with an even count of half lines, whenever the picture is turned on", "[jaguar]") {
  for (const int wait : {0, 900, 1800, 2700}) {
    Bench bench;
    bench.board->host_write(0xF0002E, 844, 0);
    bench.board->host_write(0xF0003E, 523, 0);
    while (bench.time < wait)
      bench.time = bench.board->begin_slice(bench.time);
    bench.board->host_write(0xF00028, 0x6C1, bench.time);
    int seen = 0;
    for (const std::int64_t end = bench.time + 40'000; bench.time < end;) {
      bench.time = bench.board->begin_slice(bench.time);
      bench.board->run_rest();
      const bool second = (bench.board->host_read(0xF00004, bench.time) & 0x400) != 0;
      const int count = bench.board->host_read(0xF00006, bench.time) & 0x7FF;
      if (count > 1) {
        CHECK((count & 1) == (second ? 1 : 0));
        ++seen;
      }
    }
    CHECK(seen > 0);
  }
}

TEST_CASE("Jaguar: a state goes on as the console did", "[jaguar]") {
  TestMachine machine("jaguar", "ntsc");
  if (const auto file = kCartridges / "tempst2k/tempest 2000 (world).j64"; std::filesystem::exists(file))
    machine.insert_file("cartridge", file);
  cores::testing::check_replay(machine, 400, [](int frame) -> std::vector<std::string> {
    return frame % 50 < 5 ? std::vector<std::string>{"P1 B"} : std::vector<std::string>{};
  });
}

TEST_CASE("Jaguar: its cartridges start (local)", "[jaguar]") {
  for (const char* name :
       {"atarikrt/atari karts (world).j64", "avsp/alien vs predator (world).j64",
        "cybermor/cybermorph (world) (rev 2).j64", "doom/doom (world).j64", "ironsold/iron soldier (world) (v1.04).j64",
        "raiden/raiden (world).j64", "rayman/rayman (world).j64", "tempst2k/tempest 2000 (world).j64",
        "wolfn3d/wolfenstein 3d (world).j64"}) {
    if (!std::filesystem::exists(kCartridges / name))
      SKIP("tests/data/local/consoles/jaguar isn't there");
    INFO(name);
    TestMachine machine("jaguar", "ntsc");
    machine.insert_file("cartridge", kCartridges / name);
    machine.run(900);                 // the console's own title, and the game's first pictures
    auto most = machine.lit_pixels(); // the games fade out and in again
    for (int i = 0; i < 12; ++i) {
      machine.press({"P1 B"}, 5);
      machine.run(60);
      most = std::max(most, machine.lit_pixels());
    }
    CHECK(most > 2000);
  }
}

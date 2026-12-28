// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/laser500_tape/laser500_tape.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <exception>
#include <new>
#include <span>
#include <stdexcept>
#include <vector>

using namespace vitrine;

namespace {

// 2018 A=&H89A5:..., its link as the ROM leaves it.
const std::vector<std::uint8_t> kProgram = {0xF1, 0xFF, 0xE2, 0x07, 0x41, 0xF0, 0x0C, 0xA5,
                                            0x89, 0x3A, 0xB6, 0x20, 0x41, 0x00, 0xC9, 0x01};

// The bytes a tape's blocks carry, by the length of the second cycle of each bit.
std::vector<std::uint8_t> bytes_of(const std::vector<devices::TapeBlock>& blocks) {
  constexpr int kLongerThanShort = 1458;
  std::vector<std::uint8_t> bytes;
  std::vector<int> cycles;
  int bits = 0;
  unsigned value = 0;
  bool first = true;
  for (const auto& run : devices::tape_signal(blocks)) {
    if (!run.level) {
      continue;
    }
    if (first) { // each bit's short cycle
      first = false;
      continue;
    }
    if (run.tstates < kLongerThanShort && cycles.empty()) {
      cycles.push_back(1); // the first of a one's two
      continue;
    }
    value = (value << 1) | (cycles.empty() ? 0u : 1u);
    cycles.clear();
    first = true;
    if (++bits == 8) {
      bytes.push_back(static_cast<std::uint8_t>(value));
      value = 0;
      bits = 0;
    }
  }
  return bytes;
}

} // namespace

TEST_CASE("Laser 500 tapes: a program from memory becomes a tape", "[tape][laser500]") {
  REQUIRE(devices::is_laser500_program(kProgram));
  const auto bytes = bytes_of(devices::laser500_tape_blocks(kProgram, "cross chase.bin"));
  REQUIRE(devices::is_laser500_cas(bytes));
  const auto files = devices::laser500_tape_files(bytes);
  REQUIRE(files.size() == 1);
  CHECK(files[0].name == "crosschase");
  CHECK(files[0].type == devices::Laser500TapeFile::kMemory);
  CHECK(files[0].start == devices::kLaser500Program);
  CHECK(files[0].sum_right);
  auto wanted = kProgram;
  wanted[0] = 0xFF;
  CHECK(files[0].data == wanted);
  CHECK(bytes_of(devices::laser500_tape_blocks(bytes, "tape.cas")) == bytes);
}

TEST_CASE("Laser 500 tapes: damaged and other files", "[tape][laser500]") {
  auto bytes = bytes_of(devices::laser500_tape_blocks(kProgram, "x.bin"));
  bytes[bytes.size() - 25] ^= 1;
  const auto files = devices::laser500_tape_files(bytes);
  REQUIRE(files.size() == 1);
  CHECK_FALSE(files[0].sum_right);
  CHECK_FALSE(devices::is_laser500_program(std::vector<std::uint8_t>(100)));
  CHECK_FALSE(devices::is_laser500_cas(std::vector<std::uint8_t>(100, 0x80)));
  CHECK_THROWS_AS(devices::laser500_tape_blocks(std::vector<std::uint8_t>(3), "x.bin"), devices::TapeFormatError);
}

TEST_CASE("Laser 500 tapes: a memory program keeps a complete end address", "[tape][laser500]") {
  std::vector<std::uint8_t> program = kProgram;
  program[0] = 0xFF;
  const auto bytes = bytes_of(devices::laser500_tape_blocks(program, "end.bin"));
  const auto files = devices::laser500_tape_files(bytes);

  REQUIRE(files.size() == 1);
  CHECK(files[0].type == devices::Laser500TapeFile::kMemory);
  CHECK(files[0].start == devices::kLaser500Program);
  CHECK(files[0].end == static_cast<std::uint16_t>(devices::kLaser500Program + program.size()));
  CHECK(files[0].data == program);
  CHECK(files[0].sum_right);
}

TEST_CASE("Laser 500 tapes: a short data range is zero and never wrapped", "[tape][laser500]") {
  std::vector<std::uint8_t> bytes(255, 0x80);
  bytes.insert(bytes.end(), 5, 0xFE);
  bytes.push_back(devices::Laser500TapeFile::kMemory);
  bytes.insert(bytes.end(), {'X', '\0'});
  bytes.insert(bytes.end(), 10, 0x80);
  bytes.push_back(0xFF);
  bytes.push_back(0x04);
  bytes.push_back(0x00);
  bytes.push_back(0x01);
  bytes.push_back(0x00);
  bytes.push_back(0x7A);
  bytes.push_back(0x00);

  const auto files = devices::laser500_tape_files(bytes);
  REQUIRE(files.size() == 1);
  CHECK(files[0].start == 0x0004);
  CHECK(files[0].end == 0x0001);
  CHECK(files[0].data.empty());
  CHECK_FALSE(files[0].sum_right);
}

TEST_CASE("Laser 500 tapes: the ROM's first loaded FF byte is put back in a bin", "[tape][laser500]") {
  std::vector<std::uint8_t> program = kProgram;
  program[0] = 0xF1;
  REQUIRE(devices::is_laser500_program(program));

  const auto blocks = devices::laser500_tape_blocks(program, "first.bin");
  const auto bytes = bytes_of(blocks);
  const auto files = devices::laser500_tape_files(bytes);

  REQUIRE(files.size() == 1);
  std::vector<std::uint8_t> wanted = program;
  // A saved memory image replaces &F1 only after &FF has been loaded as &F1 by the ROM.
  wanted[0] = 0xFF;
  CHECK(files[0].data == wanted);
  CHECK(files[0].sum_right);
}

namespace vitrine::devices {

TEST_CASE("Laser 500 tape damage: every prefix through the first 300 bytes", "[tape][laser500][damage]") {
  const auto image = bytes_of(laser500_tape_blocks(::kProgram, "damage.bin"));
  for (std::size_t length = 0; length <= 300 && length <= image.size(); ++length) {
    INFO("prefix length " << length);
    const std::vector<std::uint8_t> cut(image.begin(), image.begin() + static_cast<std::ptrdiff_t>(length));
    const bool is_cas = is_laser500_cas(cut);
    const bool is_program = is_laser500_program(cut);
    if (is_cas) {
      CHECK_FALSE(is_program);
    }
    if (is_program) {
      CHECK_FALSE(is_cas);
    }
    CHECK((laser500_tape_files(cut).empty() || is_cas || is_program));
    bool accepted = false;
    bool format_error = false;
    try {
      const auto blocks = laser500_tape_blocks(cut, "damage.bin");
      accepted = blocks.empty() == false;
    } catch (const TapeFormatError&) {
      format_error = true;
    } catch (const std::bad_alloc&) {
      FAIL("std::bad_alloc");
    } catch (const std::length_error&) {
      FAIL("std::length_error");
    } catch (const std::out_of_range&) {
      FAIL("std::out_of_range");
    } catch (const std::exception& error) {
      FAIL(error.what());
    } catch (...) {
      FAIL("unknown exception");
    }
    CHECK((accepted || format_error));
  }
}

TEST_CASE("Laser 500 tape damage: heading and start addresses at their limits", "[tape][laser500][damage]") {
  std::vector<std::uint8_t> bytes(255, 0x80);
  bytes.insert(bytes.end(), 5, 0xFE);
  bytes.push_back(Laser500TapeFile::kMemory);
  bytes.insert(bytes.end(), {'X', '\0'});
  bytes.insert(bytes.end(), 10, 0x80);
  bytes.push_back(0xFF);

  bytes.push_back(0xFF);
  bytes.push_back(0xFF);
  bytes.push_back(0xFF);
  bytes.push_back(0xFF);
  bytes.push_back(0x7A);
  bytes.push_back(0x00);
  const auto largest = laser500_tape_files(bytes);
  REQUIRE(largest.size() == 1);
  CHECK(largest[0].start == 0xFFFF);
  CHECK(largest[0].end == 0xFFFF);
  CHECK(largest[0].data.empty());
  CHECK_FALSE(largest[0].sum_right);

  bytes[bytes.size() - 6] = 0;
  bytes[bytes.size() - 5] = 0;
  bytes[bytes.size() - 4] = 0;
  bytes[bytes.size() - 3] = 0;
  const auto zero = laser500_tape_files(bytes);
  REQUIRE(zero.size() == 1);
  CHECK(zero[0].start == 0);
  CHECK(zero[0].end == 0);
  CHECK(zero[0].data.empty());
  CHECK_FALSE(zero[0].sum_right);
}

TEST_CASE("Laser 500 tape damage: cuts through the data address words", "[tape][laser500][damage]") {
  std::vector<std::uint8_t> bytes(255, 0x80);
  bytes.insert(bytes.end(), 5, 0xFE);
  bytes.push_back(Laser500TapeFile::kMemory);
  bytes.insert(bytes.end(), {'X', '\0'});
  bytes.insert(bytes.end(), 10, 0x80);
  bytes.push_back(0xFF);
  for (const std::uint8_t value : {std::uint8_t{0x04}, std::uint8_t{0x00}, std::uint8_t{0x14}, std::uint8_t{0x00}}) {
    bytes.push_back(value);
  }
  bytes.insert(bytes.end(), 16, 'A');
  bytes.push_back(0);
  bytes.push_back(0);

  for (std::size_t length = 255; length <= bytes.size(); ++length) {
    INFO("heading or data length " << length);
    const std::vector<std::uint8_t> cut(bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(length));
    try {
      const auto files = laser500_tape_files(cut);
      CHECK((files.empty() || files[0].data.size() <= 16));
    } catch (const std::exception& error) {
      FAIL(error.what());
    } catch (...) {
      FAIL("unknown exception");
    }
  }
}

TEST_CASE("Laser 500 tape damage: hostile all-byte and empty inputs", "[tape][laser500][damage]") {
  for (const std::uint8_t value : {static_cast<std::uint8_t>(0), static_cast<std::uint8_t>(0xFF)}) {
    const std::vector<std::uint8_t> image(300, value);
    CHECK_FALSE(is_laser500_cas(image));
    CHECK_FALSE(is_laser500_program(image));
    CHECK(laser500_tape_files(image).empty());
  }
  const std::vector<std::uint8_t> empty;
  CHECK_FALSE(is_laser500_cas(empty));
  CHECK_FALSE(is_laser500_program(empty));
  CHECK(laser500_tape_files(empty).empty());
  CHECK_THROWS_AS(laser500_tape_blocks(empty, "empty.bin"), TapeFormatError);
}

TEST_CASE("Laser 500 tape damage: short and reversed data ranges", "[tape][laser500][damage]") {
  std::vector<std::uint8_t> bytes(255, 0x80);
  bytes.insert(bytes.end(), 5, 0xFE);
  bytes.push_back(Laser500TapeFile::kMemory);
  bytes.insert(bytes.end(), {'X', '\0'});
  bytes.insert(bytes.end(), 10, 0x80);
  bytes.push_back(0xFF);
  bytes.push_back(0x04);
  bytes.push_back(0x00);
  bytes.push_back(0x01);
  bytes.push_back(0x00);
  bytes.push_back(0);
  bytes.push_back(0);

  const auto reversed = laser500_tape_files(bytes);
  REQUIRE(reversed.size() == 1);
  CHECK(reversed[0].start == 0x0004);
  CHECK(reversed[0].end == 0x0001);
  CHECK(reversed[0].data.empty());
  CHECK_FALSE(reversed[0].sum_right);
}

} // namespace vitrine::devices

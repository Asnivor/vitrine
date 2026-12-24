// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/laser500_tape/laser500_tape.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <span>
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

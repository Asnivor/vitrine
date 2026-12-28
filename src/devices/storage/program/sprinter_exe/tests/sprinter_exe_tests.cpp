// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/pc/pc_formats.h"
#include "devices/storage/program/sprinter_exe/sprinter_exe.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace {

std::vector<std::uint8_t> program_of(std::size_t size) {
  std::vector<std::uint8_t> program(size);
  program[0] = 'E';
  program[1] = 'X';
  program[2] = 'E';
  program[5] = 2; // the code is at &200
  for (std::size_t at = 0x200; at < size; ++at) {
    program[at] = static_cast<std::uint8_t>(at * 7);
  }
  return program;
}

} // namespace

TEST_CASE("Sprinter programs are told from a PC's", "[sprinter][media]") {
  using namespace vitrine::devices;
  CHECK(is_sprinter_exe(program_of(3000)));
  CHECK_FALSE(is_sprinter_exe(std::vector<std::uint8_t>{'M', 'Z', 0x90, 0}));
  CHECK_FALSE(is_sprinter_exe(program_of(0x200))); // nothing after its header
  CHECK(sprinter_exe_name("Cross Chase (2018-10-29)(Caruso, Fabrizio).exe") == "CROSSCHA.EXE");
  CHECK(sprinter_exe_name("a/b/fn.exe") == "FN.EXE");
  CHECK(sprinter_exe_name("(1).exe") == "PROGRAM.EXE");
}

TEST_CASE("A Sprinter program is put on a disk of its own", "[sprinter][media]") {
  using namespace vitrine::devices;
  const auto program = program_of(3000);
  const auto disk = disk_with_sprinter_exe(program, "test.exe");
  REQUIRE(disk.size() == 737280);
  const auto geometry = pc_disk_geometry(disk);
  REQUIRE(geometry.has_value());
  CHECK(geometry->cylinders == 80);
  CHECK(geometry->sectors_per_track == 9);
  // Media byte, end mark, then the chain 2, 3, 4.
  const std::vector<std::uint8_t> table(disk.begin() + 512, disk.begin() + 520);
  CHECK(table == std::vector<std::uint8_t>{0xF9, 0xFF, 0xFF, 0x03, 0x40, 0x00, 0xFF, 0x0F});
  constexpr std::ptrdiff_t kRoot = 7 * 512;
  CHECK(std::string(disk.begin() + kRoot, disk.begin() + kRoot + 11) == "TEST    EXE");
  constexpr std::ptrdiff_t kData = 14 * 512;
  CHECK(std::vector<std::uint8_t>(disk.begin() + kData, disk.begin() + kData + 3000) == program);
}

TEST_CASE("Sprinter EXE: every cut prefix is refused or is not recognised", "[sprinter][media][damage]") {
  using namespace vitrine::devices;
  const auto valid = program_of(3000);
  for (std::size_t length = 0; length <= valid.size() && length <= 300; ++length) {
    INFO(length);
    std::span<const std::uint8_t> cut(valid.data(), length);
    CHECK_FALSE(is_sprinter_exe(cut));
  }
}

TEST_CASE("Sprinter EXE: zero, FF and empty input is refused", "[sprinter][media][damage]") {
  using namespace vitrine::devices;
  CHECK_FALSE(is_sprinter_exe(std::vector<std::uint8_t>{}));
  CHECK_FALSE(is_sprinter_exe(std::vector<std::uint8_t>(300, 0)));
  CHECK_FALSE(is_sprinter_exe(std::vector<std::uint8_t>(300, 0xFF)));
}

TEST_CASE("Sprinter EXE: short and false headers are refused", "[sprinter][media][damage]") {
  using namespace vitrine::devices;
  for (std::size_t length = 0; length <= 0x16; ++length) {
    INFO(length);
    const auto short_file = program_of(3000);
    CHECK_FALSE(is_sprinter_exe(std::span<const std::uint8_t>(short_file.data(), length)));
  }

  std::vector<std::uint8_t> wrong{'M', 'Z', 'X'};
  wrong.resize(0x200);
  wrong[0] = 'M';
  wrong[1] = 'Z';
  wrong[2] = 'X';
  CHECK_FALSE(is_sprinter_exe(wrong));

  std::vector<std::uint8_t> code_at_end = program_of(3000);
  code_at_end[5] = 0xA4;
  code_at_end[6] = 0xFF;
  CHECK_FALSE(is_sprinter_exe(code_at_end));
}

TEST_CASE("Sprinter disk: size zero and disk cluster limits throw runtime_error", "[sprinter][media][damage]") {
  using namespace vitrine::devices;
  const std::vector<std::uint8_t> empty;
  CHECK_THROWS_AS(disk_with_sprinter_exe(empty, "empty.exe"), std::runtime_error);

  constexpr std::size_t kCluster = 1024;
  constexpr std::size_t kClusters = 713;
  const std::vector<std::uint8_t> largest(kCluster * kClusters, 0);
  const auto disk = disk_with_sprinter_exe(largest, "largest.exe");
  REQUIRE(disk.size() == 737280);
  CHECK(std::ranges::equal(std::span<const std::uint8_t>(disk).subspan(14 * 512, largest.size()), largest));

  const std::vector<std::uint8_t> too_large(kCluster * (kClusters + 1), 0);
  CHECK_THROWS_AS(disk_with_sprinter_exe(too_large, "too-large.exe"), std::runtime_error);
}

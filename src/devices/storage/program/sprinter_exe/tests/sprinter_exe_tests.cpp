// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/pc/pc_formats.h"
#include "devices/storage/program/sprinter_exe/sprinter_exe.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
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

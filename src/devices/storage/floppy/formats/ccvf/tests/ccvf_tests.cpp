// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/ccvf/ccvf.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

using namespace vitrine::devices;

TEST_CASE("CCVF: a disk there and back", "[ccvf]") {
  CcvfDisk disk;
  disk.heading = "Compucolor Virtual Floppy Disk Image\r\nLabel TEST\r\n";
  for (std::size_t index = 0; index < disk.levels.size(); ++index) {
    disk.levels[index] = static_cast<std::uint8_t>(index * 5 + index / kCcvfTrackBytes);
  }
  const auto image = write_ccvf(disk);
  CHECK(is_ccvf(image));
  const CcvfDisk again = read_ccvf(image);
  CHECK(again.levels == disk.levels);
  CHECK(again.heading == disk.heading);
  CHECK(write_ccvf(again) == image);
}

TEST_CASE("CCVF: what isn't one", "[ccvf]") {
  const auto bytes = [](const std::string& text) { return std::vector<std::uint8_t>(text.begin(), text.end()); };
  const std::string name = "Compucolor Virtual Floppy Disk Image\n";
  CHECK_FALSE(is_ccvf(bytes("Compucolor")));
  CHECK_THROWS_AS(read_ccvf(bytes("something else, of another kind altogether")), std::runtime_error);
  CHECK_THROWS_AS(read_ccvf(bytes(name)), std::runtime_error);
  CHECK_THROWS_AS(read_ccvf(bytes(name + "Track 41\n00\n")), std::runtime_error);
  CHECK_THROWS_AS(read_ccvf(bytes(name + "Track 0\nXY\n")), std::runtime_error);
  CHECK_THROWS_AS(read_ccvf(bytes(name + "Track 0\n" + std::string(4000, '0') + "\n")), std::runtime_error);
  CHECK(read_ccvf(bytes(name + "Track 1\n5A\n")).levels[kCcvfTrackBytes] == 0x5A);
}

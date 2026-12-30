// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/archimedes/floppy.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>

namespace {
using vitrine::cores::archimedes::Floppy;

TEST_CASE("Archimedes WD1772 reads the upper head and writes an interleaved ADF", "[archimedes]") {
  constexpr unsigned kStatus = Floppy::kController;
  constexpr unsigned kSector = kStatus + 8;
  constexpr unsigned kData = kStatus + 12;
  constexpr unsigned kSectorBytes = 1024;
  constexpr unsigned kUpper = 5 * kSectorBytes;
  Floppy floppy;
  std::vector<std::uint8_t> image(800 * 1024);
  image[kUpper] = 0x7e;
  floppy.insert(0, image, "scratch.adf");
  REQUIRE(floppy.current(0) == 0);
  floppy.write(Floppy::kLatchB, 8);    // MR released, double density
  floppy.write(Floppy::kLatchA, 0xce); // DS0, side 1, motor on
  CHECK(floppy.drives().at(0).motor);
  floppy.advance(8000000);
  CHECK(floppy.ready());
  floppy.write(kSector, 0);
  floppy.write(kStatus, 0x88); // Read sector, already up to speed
  unsigned received = 0;
  bool matches = true;
  for (int i = 0; i < 200000 && !floppy.intrq(); ++i) {
    floppy.advance(32);
    if (floppy.drq()) {
      const auto value = floppy.read(kData);
      matches &= received < kSectorBytes && value == image[kUpper + received];
      ++received;
    }
  }
  REQUIRE(floppy.intrq());
  REQUIRE(received == kSectorBytes);
  CHECK(matches);
  CHECK((floppy.read(kStatus) & 0x1c) == 0);
  CHECK_FALSE(floppy.intrq());
  floppy.write(kStatus, 0xa8); // Write sector
  unsigned sent = 0;
  for (int i = 0; i < 200000 && !floppy.intrq(); ++i) {
    floppy.advance(32);
    if (floppy.drq()) {
      floppy.write(kData, 0x35);
      ++sent;
    }
  }
  REQUIRE(sent == kSectorBytes);
  REQUIRE(floppy.intrq());
  const auto result = floppy.written(0, 0);
  REQUIRE(result);
  std::fill_n(image.begin() + kUpper, kSectorBytes, std::uint8_t{0x35});
  CHECK(result->image == image);
  floppy.eject(0);
  CHECK_FALSE(floppy.ready());
}
TEST_CASE("A5000 DMA reads an ADFS F sector", "[archimedes][a5000]") {
  constexpr unsigned kOutput = 0x03010fc8;
  constexpr unsigned kData = 0x03010fd4;
  constexpr unsigned kRate = 0x03010fdc;
  constexpr unsigned kDma = 0x03012000;
  constexpr unsigned kTerminal = 0x0302a000;
  Floppy floppy(true);
  std::vector<std::uint8_t> image(1600 * 1024);
  image[0] = 42;
  image[1023] = 0xa5;
  floppy.insert(0, image, "high.adf");
  floppy.write(kOutput, 0x1c);
  floppy.write(kRate, 0);
  floppy.advance(8000000);
  REQUIRE(floppy.ready());
  floppy.write(kData, 8); // Sense interrupt after reset
  floppy.read(kData);
  floppy.read(kData);
  constexpr std::uint8_t kCommands[] = {3, 0xdf, 2, 0x46, 0, 0, 0, 0, 3, 9, 0x1b, 0xff};
  for (auto value : kCommands) {
    floppy.write(kData, value);
  }
  std::vector<std::uint8_t> sector;
  for (unsigned i = 0; i < 200000 && !floppy.intrq(); ++i) {
    floppy.advance(32);
    if (floppy.drq()) {
      sector.push_back(floppy.read(sector.size() == 1023 ? kTerminal : kDma));
    }
  }
  REQUIRE(floppy.intrq());
  REQUIRE(sector.size() == 1024);
  CHECK(std::equal(sector.begin(), sector.end(), image.begin()));
  CHECK(floppy.read(kData) == 0);
}
} // namespace

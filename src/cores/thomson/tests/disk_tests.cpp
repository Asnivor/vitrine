// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/thomson/disk.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>

namespace {
using namespace vitrine::cores::thomson;

// Exercise the latch, second connector, DRQ service and native write-back together.
// At 1 MHz there are 32 clocks between bytes in double density.
void write_first_sector(DiskImage& image) {
  DiskController card;
  card.drives_[1].disk = image.disk_;
  constexpr int kCommand = DiskController::kRegisters;
  constexpr int kTrack = kCommand + 1, kSector = kCommand + 2, kData = kCommand + 3;
  constexpr int kBusy = 1, kDrq = 2;
  card.write(DiskController::kControl, 4);
  card.write(kTrack, 0);
  card.write(kSector, 1);
  card.write(kCommand, 0xa0);
  int transferred = 0;
  for (int cycle = 0; cycle < 3000000; ++cycle) {
    card.tick();
    if ((cycle & 7) != 0) {
      continue;
    }
    const auto status = card.read(kCommand, true);
    if ((status & kBusy) == 0) {
      break;
    }
    if ((status & kDrq) != 0) {
      card.write(kData, static_cast<std::uint8_t>(transferred));
      ++transferred;
    }
  }
  REQUIRE(transferred == 256);
  REQUIRE(image.disk_->has_writes());
}

TEST_CASE("CD 90-640 writes a double density FD and preserves side two", "[thomson][cd90]") {
  std::vector<std::uint8_t> data(327680, 0xe5);
  DiskImage image(data);
  write_first_sector(image);
  for (int i = 0; i < 256; ++i) {
    data[i] = static_cast<std::uint8_t>(i);
  }
  CHECK(image.save() == data);
}

TEST_CASE("CD 90-640 writes SAP data with a new checksum (local)", "[thomson][cd90]") {
  const auto path = std::filesystem::path(VITRINE_SOURCE_DIR) /
                    "tests/data/local/thomson/tosec-2025/Thomson/MO5/Operating Systems/[SAP]/MO5 Disk BASIC v1.1 "
                    "(1985)(Microsoft)[3.5'']/MO5 Disk BASIC v1.1 (1985)(Microsoft)[3.5''].sap";
  std::ifstream input(path, std::ios::binary);
  if (!input) {
    SKIP("Missing local MO5 Disk BASIC SAP image");
  }
  const std::vector<std::uint8_t> data(std::istreambuf_iterator<char>{input}, {});
  DiskImage image(data);
  REQUIRE(image.sap_);
  REQUIRE(image.save() == data);
  write_first_sector(image);
  const auto saved = image.save();
  for (int i = 0; i < 256; ++i) {
    REQUIRE(saved[70 + i] == (i ^ 0xb3));
  }
  CHECK(std::equal(saved.begin() + 328, saved.end(), data.begin() + 328));
  DiskImage restored(saved);
  CHECK(restored.save() == saved);
}
} // namespace

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/acorn/archimedes_formats.h"
#include "devices/storage/floppy/media/mfm_format.h"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>

namespace {
using namespace vitrine::devices;

TEST_CASE("Archimedes ADF interleaves sides and preserves every sector", "[archimedes][floppy]") {
  for (const auto count : {5u, 10u}) {
    std::vector<std::uint8_t> image(160 * count * 1024);
    for (unsigned i = 0; i < image.size(); ++i) {
      image[i] = static_cast<std::uint8_t>((i / 1024) ^ i);
    }
    auto disk = load_archimedes_disc(image);
    REQUIRE(disk.cylinders() == 80);
    REQUIRE(disk.sides() == 2);
    WeakBitRng rng;
    const auto sectors = mfm_format::decode_sectors(*disk.track(0, 1), rng);
    REQUIRE(sectors.size() == count);
    CHECK(sectors.front().data[0] == count);
    CHECK(write_archimedes_adf(disk, count == 10) == image);
  }
}

TEST_CASE("An ADF without the blank end of its disc, or with some bytes too many, is read", "[archimedes][floppy]") {
  std::vector<std::uint8_t> image(159 * 5 * 1024, 0x5A);
  auto disk = load_archimedes_disc(image);
  WeakBitRng rng;
  const auto last = mfm_format::decode_sectors(*disk.track(79, 1), rng);
  REQUIRE(last.size() == 5);
  CHECK(last.front().data == std::vector<std::uint8_t>(1024, 0));
  image.resize(160 * 5 * 1024 + 1024, 0xFF);
  CHECK(write_archimedes_adf(load_archimedes_disc(image), false).size() == 160 * 5 * 1024);
  CHECK(adf_kind(image) == AdfKind::Double);
  image.resize(159 * 10 * 1024);
  CHECK(adf_kind(image) == AdfKind::High);
  image.resize(2000);
  CHECK_THROWS_AS(load_archimedes_disc(image), DiskFormatError);
}

TEST_CASE("Archimedes truncated protected images are rejected", "[archimedes][floppy]") {
  for (const std::string magic : {"APDX0001", "JFDI"}) {
    const std::vector<std::uint8_t> data(magic.begin(), magic.end());
    CHECK_THROWS_AS(load_archimedes_disc(data), DiskFormatError);
  }
}

TEST_CASE("Archimedes local ADF, JFD and APD media have readable tracks", "[archimedes][floppy]") {
  const auto root = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/archimedes";
  for (const std::string extension : {".adf", ".jfd", ".apd"}) {
    const auto folder = root / (extension == ".apd" ? "mame-sl/archimedes" : "tosec/Acorn/Archimedes/Games");
    if (!std::filesystem::exists(folder)) {
      SKIP("Local Archimedes discs unavailable");
    }
    bool found = false;
    for (const auto& entry : std::filesystem::recursive_directory_iterator(folder)) {
      if (entry.path().extension() != extension) {
        continue;
      }
      CAPTURE(entry.path());
      std::ifstream stream(entry.path(), std::ios::binary);
      std::vector<std::uint8_t> data(static_cast<std::size_t>(entry.file_size()));
      REQUIRE(stream.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(data.size())));
      const auto disk = load_archimedes_disc(data);
      REQUIRE(disk.track(0, 0));
      WeakBitRng rng;
      CHECK_FALSE(mfm_format::decode_sectors(*disk.track(0, 0), rng).empty());
      found = true;
      break;
    }
    CHECK(found);
  }
}
} // namespace

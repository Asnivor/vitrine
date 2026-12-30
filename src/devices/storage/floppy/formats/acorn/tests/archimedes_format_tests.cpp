// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/acorn/acorn_formats.h"
#include "devices/storage/floppy/formats/acorn/archimedes_formats.h"
#include "devices/storage/floppy/media/fm_format.h"
#include "devices/storage/floppy/media/mfm_format.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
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

TEST_CASE("Acorn DSD images interleave sides by track", "[archimedes][floppy]") {
  std::vector<std::uint8_t> image(20 * 2 * 10 * 256);
  for (std::size_t i = 0; i < image.size(); ++i) {
    image[i] = static_cast<std::uint8_t>((i / 256) ^ i);
  }
  auto disk = vitrine::devices::load_acorn_disc("test.dsd", image);
  REQUIRE(disk.cylinders() == 20);
  REQUIRE(disk.sides() == 2);
  vitrine::devices::WeakBitRng rng;
  const auto sectors = vitrine::devices::fm_format::decode_sectors(*disk.track(0, 1), rng);
  REQUIRE(sectors.size() == 10);
  // Track 0, side 1 starts 2560 bytes into a DSD image: 10 sectors of 256.
  CHECK(sectors.front().data == std::vector<std::uint8_t>(image.begin() + 2560, image.begin() + 2816));
  CHECK(vitrine::devices::acorn_disc_from_flux(disk, "test.dsd") == image);
}

TEST_CASE("Acorn Torch CPN directories list only COM entries", "[archimedes][floppy]") {
  std::vector<std::uint8_t> directory(32, ' ');
  directory[0] = 1;
  directory[3] = 0;
  directory[4] = 7;
  for (std::size_t i = 0; i < 5; ++i) {
    directory[5 + i] = static_cast<std::uint8_t>("HELLO"[i]);
  }
  directory[13] = 'C';
  directory[14] = 'O';
  directory[15] = 'M';
  directory[16] = 0xFF;
  directory[17] = 0xFF;
  for (std::size_t i = 0; i < 5; ++i) {
    directory[21 + i] = static_cast<std::uint8_t>("ERASE"[i]);
  }
  CHECK(vitrine::devices::is_torch_cpn_disc(directory));
  CHECK(vitrine::devices::torch_cpn_programs(directory) == std::vector<std::string>{"HELLO"});
}

TEST_CASE("Acorn FSD sector data and size code survive loading", "[archimedes][floppy]") {
  std::vector<std::uint8_t> fsd(275, 0);
  fsd[0] = 'F';
  fsd[1] = 'S';
  fsd[2] = 'D';
  fsd[8] = 0; // The title is empty.
  fsd[9] = 0; // The last track number is 0, so one track follows.
  fsd[10] = 0;
  fsd[11] = 1;
  fsd[12] = 0xFF; // One readable sector.
  fsd[13] = 0;
  fsd[14] = 0;
  fsd[15] = 0;
  fsd[16] = 1; // 256 bytes.
  fsd[17] = 1; // The size code for 256-byte data.
  fsd[18] = 0; // No sector error.
  for (std::size_t i = 0; i < 256; ++i) {
    fsd[19 + i] = 0xA5;
  }
  auto disk = vitrine::devices::load_acorn_disc("test.fsd", fsd);
  vitrine::devices::WeakBitRng rng;
  const auto sectors = vitrine::devices::fm_format::decode_sectors(*disk.track(0, 0), rng);
  REQUIRE(sectors.size() == 1);
  CHECK(sectors.front().r == 0);
  CHECK(sectors.front().data.front() == 0xA5);
  CHECK(sectors.front().data.size() == 256);
}

TEST_CASE("Archimedes JFD sector flags and 512-byte size are kept", "[archimedes][floppy]") {
  std::vector<std::uint8_t> jfd(572, 0);
  std::copy_n("JFDI", 4, jfd.begin());
  const auto word = [&jfd](std::size_t at, std::uint32_t value) {
    jfd[at] = static_cast<std::uint8_t>(value);
    jfd[at + 1] = static_cast<std::uint8_t>(value >> 8);
    jfd[at + 2] = static_cast<std::uint8_t>(value >> 16);
    jfd[at + 3] = static_cast<std::uint8_t>(value >> 24);
  };
  word(24, 36);         // Track offsets begin at offset 36.
  word(28, 44);         // The sector table begins at offset 44.
  word(32, 60);         // The data body begins at offset 60.
  word(36, 0);          // Track 0 uses table offset 0.
  word(40, 0xFFFFFFFF); // Track 1 is absent.
  word(44, 0x00000332); // r=3, n=2, ID CRC error, data CRC error.
  word(48, 0);          // Sector body offset 0.
  word(52, 0xFFFFFFFF); // End of the sector list.
  for (std::size_t i = 0; i < 512; ++i) {
    jfd[60 + i] = static_cast<std::uint8_t>(i);
  }
  auto disk = vitrine::devices::load_archimedes_disc(jfd);
  vitrine::devices::WeakBitRng rng;
  const auto sectors = vitrine::devices::mfm_format::decode_sectors(*disk.track(0, 0), rng);
  REQUIRE(sectors.size() == 1);
  CHECK(sectors.front().r == 3);
  CHECK(sectors.front().n == 2);
  CHECK_FALSE(sectors.front().id_crc_ok);
  CHECK_FALSE(sectors.front().data_crc_ok);
  CHECK(sectors.front().data.size() == 512);
  CHECK(sectors.front().data.front() == 0);
  CHECK(sectors.front().data.back() == 255);
}

TEST_CASE("Archimedes APD raw cells use the MSB of each sample byte", "[archimedes][floppy]") {
  constexpr std::size_t kSurfaces = 166;
  constexpr std::size_t kData = 8 + 12 * kSurfaces;
  std::vector<std::uint8_t> apd(kData + 1, 0);
  std::copy_n("APDX0001", 8, apd.begin());
  apd[8] = 8; // Track 0, density 0 has eight raw cells.
  apd[kData] = 0xA5;
  auto disk = vitrine::devices::load_archimedes_disc(apd);
  REQUIRE(disk.track(0, 0));
  CHECK(disk.track(0, 0)->cell_count() == 8);
  // Window 16 wraps the eight-cell track, so the 10100101 pattern repeats.
  CHECK(disk.track(0, 0)->window16(0) == 0xA5A5);
}

TEST_CASE("Archimedes FluxDisk writes save and restore from a second disk", "[archimedes][floppy]") {
  std::vector<std::uint8_t> image(160 * 5 * 1024, 0x5A);
  auto first = vitrine::devices::load_archimedes_disc(image);
  vitrine::devices::MfmTrackWriter first_writer;
  first_writer.write_bytes(0x11, 16);
  const auto first_track = first_writer.build();
  first.write_track(0, 0, first_track);

  std::vector<std::byte> state;
  {
    auto archive = vitrine::emu::StateArchive::writer(state);
    first.sync_writes(archive);
  }

  vitrine::devices::MfmTrackWriter second_writer;
  second_writer.write_bytes(0x22, 16);

  auto second = vitrine::devices::load_archimedes_disc(image);
  REQUIRE(second.track(0, 1));
  const auto original_side1 = second.track(0, 1)->packed_cells();
  first.write_track(0, 1, second_writer.build());
  {
    auto archive = vitrine::emu::StateArchive::reader(state);
    second.sync_writes(archive);
  }
  REQUIRE(second.track(0, 0));
  CHECK(second.track(0, 0)->packed_cells() == first_track->packed_cells());
  REQUIRE(second.track(0, 1));
  CHECK(second.track(0, 1)->packed_cells() == original_side1);

  second.write_track(0, 1, second_writer.build());
  CHECK(second.track(0, 1)->packed_cells() == first.track(0, 1)->packed_cells());
}

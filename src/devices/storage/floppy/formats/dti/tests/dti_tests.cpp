// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/dti/dti.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <stdexcept>
#include <vector>

namespace vitrine::devices {
namespace {

std::vector<std::uint8_t> catalogue_block() {
  return {0x04, 0x10, 0x00, 0x01, 0x00, 0x01, 'A', 0x03, 0x00, 0x80, 0x40};
}

DtiImage catalogue_image() {
  DtiImage image = blank_dti(40, 1, 2304);
  image.tracks_per_side = 2;
  image.tracks.resize(2);
  image.tracks[0].flags = 0;
  image.tracks[0].data = {0xFF, 0xFF, 0x2A};
  const auto catalogue = catalogue_block();
  image.tracks[0].data.insert(image.tracks[0].data.end(), catalogue.begin(), catalogue.end());
  image.tracks[1].flags = 3;
  image.tracks[1].data = {0xFF, 0xFF, 0x2A, 0x99};
  image.track_block_size = 2304;
  return image;
}

} // namespace

TEST_CASE("DTI header, tracks, flags and write/read back", "[dti]") {
  DtiImage image = blank_dti(2, 1, 16);
  image.tracks[0].flags = 1;
  image.tracks[0].data = {0xFF, 0xFF, 0x2A, 0x10};
  image.tracks[1].flags = 2;
  image.tracks[1].data = {0xFF, 0xEE};

  const auto written = write_dti(image);
  REQUIRE(written.size() == 8 + 2 * 16);
  REQUIRE(written[0] == 'H');
  CHECK(written[3] == '2');
  CHECK(written[8] == 1);
  CHECK(written[9] == 4);
  CHECK(written[10] == 0);

  const auto read = read_dti(written);
  CHECK(read.tracks_per_side == 2);
  CHECK(read.sides == 1);
  CHECK(read.track_block_size == 16);
  REQUIRE(read.tracks.size() == 2);
  CHECK(read.tracks[0].flags == 1);
  CHECK(read.tracks[0].data == std::vector<std::uint8_t>({0xFF, 0xFF, 0x2A, 0x10}));
  CHECK(read.find(1, 0)->flags == 2);
  CHECK(read.find(2, 0) == nullptr);
  CHECK(write_dti(read) == written);
}

TEST_CASE("DTI accepts the alternate layout and reads a catalogue", "[dti]") {
  DtiImage image = blank_dti(2, 1, 16);
  image.tracks[0].data = {0xFF, 0xFF, 0x2A};
  const auto catalogue = catalogue_block();
  image.tracks[0].data.insert(image.tracks[0].data.end(), catalogue.begin(), catalogue.end());

  std::vector<std::uint8_t> alternate{'H', '2', 'G', '2', 2, 1, 16, 0};
  for (std::size_t i = 0; i < 2; ++i) {
    alternate.push_back(static_cast<std::uint8_t>(i));
    alternate.push_back(static_cast<std::uint8_t>(image.tracks[i].data.size()));
    alternate.push_back(0);
    alternate.insert(alternate.end(), 16 - image.tracks[i].data.size(), 0);
  }
  // The three bytes above are a track header; the first block's used count is 14.
  alternate[10] = 14;
  alternate.resize(8 + 2 * (3 + 16));
  alternate[8] = 0;
  alternate[9] = 14;
  alternate[10] = 0;
  std::copy(image.tracks[0].data.begin(), image.tracks[0].data.end(), alternate.begin() + 11);

  const auto read = read_dti(alternate);
  CHECK(read.tracks[0].data.size() == 14);
  const auto found = dti_catalogue(read);
  REQUIRE(found.has_value());
  CHECK(found->tracks == 4);
  CHECK(found->block_length == 16);
  CHECK(found->track_files == std::vector<std::uint8_t>({1, 0}));
  REQUIRE(found->files.size() == 1);
  CHECK(found->files[0].name == "A");
  CHECK(found->files[0].length == 3);
  CHECK(found->files[0].address == 0x4080);
  CHECK(found->free_bytes == 16);
}

TEST_CASE("DTI damage throws runtime_error", "[dti]") {
  CHECK_FALSE(is_dti({}));
  CHECK_FALSE(is_dti(std::vector<std::uint8_t>{'X', '2', 'G', '2'}));
  CHECK_THROWS_AS(read_dti(std::vector<std::uint8_t>{'X', '2', 'G', '2'}), std::runtime_error);
  CHECK_THROWS_AS(read_dti(std::vector<std::uint8_t>{'H', '2', 'G', '2'}), std::runtime_error);

  auto bad = write_dti(blank_dti(2, 1, 16));
  bad[6] = 3;
  bad[7] = 0;
  CHECK_THROWS_AS(read_dti(bad), std::runtime_error);

  DtiImage too_large = blank_dti(1, 1, 3);
  too_large.tracks[0].data.push_back(1);
  CHECK_THROWS_AS(write_dti(too_large), std::runtime_error);
}

} // namespace vitrine::devices

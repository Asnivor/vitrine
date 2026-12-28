// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/nib/nib.h"
#include "devices/storage/floppy/media/gcr_disk.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace {

std::vector<std::uint8_t> nib(std::uint8_t half_track, std::uint8_t zone, const std::vector<std::uint8_t>& track) {
  std::vector<std::uint8_t> data(0x100, 0);
  const std::string signature = "MNIB-1541-RAW";
  std::ranges::copy(signature, data.begin());
  data[0x10] = half_track;
  data[0x11] = zone;
  data.insert(data.end(), track.begin(), track.end());
  return data;
}

} // namespace

namespace vitrine::devices {

TEST_CASE("NIB signature, speed zones and special tracks", "[floppy][nib]") {
  std::vector<std::uint8_t> good = nib(2, 3, std::vector<std::uint8_t>(0x2000, 0xFF));
  CHECK(is_nib(good));
  CHECK_FALSE(is_nbz(good));
  const auto killer = load_nib(good);
  // Zone 3 is 7692 bytes; a track of sync bytes is a ring of 1 bits.
  CHECK(killer.tracks[0].zone == 3);
  CHECK(killer.tracks[0].bits.size() == 7692);
  CHECK(killer.tracks[0].bits.front() == 0xFF);
  CHECK(killer.tracks[0].bits.back() == 0xFF);

  std::vector<std::uint8_t> unformatted = nib(4, 2, std::vector<std::uint8_t>(0x2000, 0x55));
  const auto disk = load_nib(unformatted);
  CHECK(disk.tracks[2].bits.empty());
  CHECK(disk.tracks[2].bit_count == 0);
}

TEST_CASE("NIB repeats a revolution and cuts to the matching length", "[floppy][nib]") {
  std::vector<std::uint8_t> track(7000);
  for (std::size_t i = 0; i < track.size(); ++i) {
    track[i] = static_cast<std::uint8_t>(i * 37u + 0x13u);
  }
  std::fill_n(track.begin(), 8, 0xFF);
  std::vector<std::uint8_t> raw(0x2000);
  for (std::size_t i = 0; i < raw.size(); ++i) {
    raw[i] = track[i % track.size()];
  }
  const auto revolution = find_revolution(raw, 7142);
  CHECK(revolution.length == 7000);
  CHECK(revolution.start < raw.size());

  std::vector<std::uint8_t> image = nib(18, 2, raw);
  const auto disk = load_nib(image);
  CHECK(disk.tracks[16].bits.size() == 7000);
  CHECK(disk.tracks[16].bit_count == 7000 * 8);
}

TEST_CASE("NBZ whole-NIB LZ77 read-back", "[floppy][nib]") {
  const auto image = nib(2, 3, std::vector<std::uint8_t>(0x2000, 0x55));
  std::vector<std::uint8_t> nbz;
  nbz.push_back(0xFE);
  nbz.insert(nbz.end(), image.begin(), image.end());
  CHECK(is_nbz(nbz));
  CHECK_FALSE(is_nib(nbz));
  const auto disk = load_nib(nbz);
  CHECK(disk.tracks[0].bits.empty());
}

TEST_CASE("NIB damaged input is refused or safely incomplete", "[floppy][nib]") {
  CHECK_FALSE(is_nib(std::vector<std::uint8_t>{}));
  CHECK_THROWS_AS(load_nib(std::vector<std::uint8_t>{}), GcrFormatError);

  auto wrong = nib(2, 3, std::vector<std::uint8_t>(0x2000, 0xFF));
  wrong[0] = 'X';
  CHECK_FALSE(is_nib(wrong));
  CHECK_THROWS_AS(load_nib(wrong), GcrFormatError);

  auto truncated = nib(2, 3, std::vector<std::uint8_t>(32, 0xFF));
  CHECK_NOTHROW(load_nib(truncated));
  CHECK(load_nib(truncated).tracks[0].bits.empty());

  std::vector<std::uint8_t> bad_nbz{0xFE, 0xFE};
  CHECK_THROWS_AS(load_nib(bad_nbz), GcrFormatError);
}

TEST_CASE("NIB every first part of an image is cut short or incomplete", "[floppy][nib][damage]") {
  std::vector<std::uint8_t> good = nib(2, 3, std::vector<std::uint8_t>(0x2000, 0xFF));
  for (std::size_t length = 0; length <= 300; ++length) {
    std::vector<std::uint8_t> cut = good;
    cut.resize(length);
    if (is_nib(cut)) {
      const auto disk = load_nib(cut);
      CHECK(disk.tracks[0].bits.empty());
    } else {
      CHECK_THROWS_AS(load_nib(cut), GcrFormatError);
    }
  }
}

TEST_CASE("NIB cuts in the header and the first track remain safe", "[floppy][nib][damage]") {
  const std::vector<std::size_t> cuts = {1, 0x10, 0xFF, 0x100, 0x101, 0x200, 0x1000, 0x20FF};
  for (const std::size_t length : cuts) {
    std::vector<std::uint8_t> cut = nib(18, 2, std::vector<std::uint8_t>(0x2000, 0x55));
    cut.resize(length);
    if (is_nib(cut)) {
      CHECK_NOTHROW(load_nib(cut));
    } else {
      CHECK_THROWS_AS(load_nib(cut), GcrFormatError);
    }
  }
}

TEST_CASE("NIB empty, zero and FF images are refused or safely incomplete", "[floppy][nib][damage]") {
  CHECK_FALSE(is_nib(std::vector<std::uint8_t>{}));
  CHECK_THROWS_AS(load_nib(std::vector<std::uint8_t>{}), GcrFormatError);
  for (const std::uint8_t byte : {std::uint8_t{0}, std::uint8_t{0xFF}}) {
    std::vector<std::uint8_t> image(0x2100, byte);
    CHECK_FALSE(is_nib(image));
    CHECK_THROWS_AS(load_nib(image), GcrFormatError);
  }
}

TEST_CASE("NIB finding a revolution rejects a raw read shorter than 256 bytes", "[floppy][nib][damage]") {
  for (const std::size_t size : {std::size_t{0}, std::size_t{1}, std::size_t{255}}) {
    std::vector<std::uint8_t> raw(size, 0);
    CHECK(find_revolution(raw, 7142).length == 0);
  }
}

} // namespace vitrine::devices

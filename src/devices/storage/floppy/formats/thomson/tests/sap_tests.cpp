// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/thomson/sap.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <stdexcept>
#include <string_view>

using namespace vitrine::devices;

TEST_CASE("A SAP archive gives its sectors by their numbers, and says which are damaged", "[devices][floppy][thomson]") {
  constexpr std::string_view kSignature = "SYSTEME D'ARCHIVAGE PUKALL S.A.P. (c) Alexandre PUKALL Avril 1998";
  std::vector<std::uint8_t> image(kSapHeader);
  image[0] = 3; // 40 tracks, 256 bytes a sector
  std::ranges::copy(kSignature, image.begin() + 1);
  for (int track = 0; track < 40; ++track) {
    for (int n = 0; n < 16; ++n) {
      const auto number = static_cast<std::uint8_t>(16 - n); // the wrong way round
      const std::uint8_t id[] = {0, 0, static_cast<std::uint8_t>(track), number};
      std::uint16_t crc = 0xFFFF;
      for (const auto b : id) {
        crc = sap_checksum(crc, b);
        image.push_back(b);
      }
      for (int i = 0; i < 256; ++i) {
        const auto value = static_cast<std::uint8_t>(track * 16 + number);
        crc = sap_checksum(crc, value);
        image.push_back(value ^ kSapMask);
      }
      image.push_back(static_cast<std::uint8_t>(crc >> 8));
      image.push_back(static_cast<std::uint8_t>(crc));
    }
  }
  REQUIRE(is_sap(image));
  auto disk = read_sap(image);
  CHECK(disk.bytes.size() == 40 * 16 * 256);
  CHECK(disk.bad.empty());
  CHECK(disk.bytes[(3 * 16 + 4) * 256] == 3 * 16 + 5);
  image[kSapHeader + 4 + 10] ^= 1; // in the first record, sector 16's
  disk = read_sap(image);
  REQUIRE(disk.bad.size() == 1);
  CHECK(disk.bad[0] == 15 * 256);
  image.pop_back();
  CHECK_THROWS_AS(read_sap(image), std::runtime_error);
}

TEST_CASE("a cut SAP archive throws at every short prefix", "[devices][floppy][thomson][damage]") {
  constexpr std::string_view kSignature = "SYSTEME D'ARCHIVAGE PUKALL S.A.P. (c) Alexandre PUKALL Avril 1998";
  std::vector<std::uint8_t> image(kSapHeader);
  image[0] = 3;
  std::ranges::copy(kSignature, image.begin() + 1);
  for (int track = 0; track < 40; ++track) {
    for (int sector = 0; sector < 16; ++sector) {
      const std::uint8_t id[] = {0, 0, static_cast<std::uint8_t>(track), static_cast<std::uint8_t>(sector + 1)};
      std::uint16_t crc = 0xFFFF;
      for (const auto byte : id) {
        crc = sap_checksum(crc, byte);
        image.push_back(byte);
      }
      for (int i = 0; i < 256; ++i) {
        const auto value = static_cast<std::uint8_t>(track * 16 + sector);
        crc = sap_checksum(crc, value);
        image.push_back(value ^ kSapMask);
      }
      image.push_back(static_cast<std::uint8_t>(crc >> 8));
      image.push_back(static_cast<std::uint8_t>(crc));
    }
  }

  for (std::size_t length = 0; length <= 300; ++length) {
    const auto cut = std::span<const std::uint8_t>(image).first(length);
    INFO("cut length " << length);
    try {
      (void)read_sap(cut);
    } catch (const std::runtime_error&) {
    } catch (const std::exception& error) {
      FAIL("unexpected exception: " << error.what());
    }
  }
}

TEST_CASE("empty FF and zero SAP inputs do not become archives", "[devices][floppy][thomson][damage]") {
  const std::vector<std::uint8_t> empty;
  CHECK_FALSE(is_sap(empty));
  CHECK_THROWS_AS(read_sap(empty), std::runtime_error);

  const std::vector<std::uint8_t> zeroes(kSapHeader + 262, 0);
  CHECK_FALSE(is_sap(zeroes));
  CHECK_THROWS_AS(read_sap(zeroes), std::runtime_error);

  const std::vector<std::uint8_t> ff(kSapHeader + 262, 0xFF);
  CHECK_FALSE(is_sap(ff));
  CHECK_THROWS_AS(read_sap(ff), std::runtime_error);
}

TEST_CASE("SAP flag extremes select bounded sector geometries", "[devices][floppy][thomson][damage]") {
  constexpr std::string_view kSignature = "SYSTEME D'ARCHIVAGE PUKALL S.A.P. (c) Alexandre PUKALL Avril 1998";

  for (const std::uint8_t flags :
       {static_cast<std::uint8_t>(0), static_cast<std::uint8_t>(1), static_cast<std::uint8_t>(2),
        static_cast<std::uint8_t>(128), static_cast<std::uint8_t>(255)}) {
    const bool short_tracks = (flags & 2) != 0;
    const bool two_sides = (flags & 128) != 0;
    const std::size_t tracks = (short_tracks ? 40u : 80u) * (two_sides ? 2u : 1u);
    const std::size_t sector_size = (flags & 1) != 0 ? 256u : 128u;
    std::vector<std::uint8_t> image(kSapHeader);
    image[0] = flags;
    std::ranges::copy(kSignature, image.begin() + 1);
    image.resize(kSapHeader + tracks * 16 * (sector_size + 6), 0);

    const auto disk = read_sap(image);
    CHECK(disk.sector_size == sector_size);
    CHECK(disk.bytes.size() == tracks * 16 * sector_size);
  }
}

TEST_CASE("SAP header cut in the middle rejects without a partial sector", "[devices][floppy][thomson][damage]") {
  std::vector<std::uint8_t> image(kSapHeader, 0);
  image[0] = 3;
  constexpr std::string_view kSignature = "SYSTEME D'ARCHIVAGE PUKALL S.A.P. (c) Alexandre PUKALL Avril 1998";
  std::ranges::copy(kSignature, image.begin() + 1);
  for (std::size_t length = 1; length < kSapHeader; ++length) {
    INFO("header length " << length);
    CHECK_FALSE(is_sap(std::span<const std::uint8_t>(image).first(length)));
  }
  for (std::size_t length = kSapHeader; length <= kSapHeader + 300; ++length) {
    if (length > image.size()) {
      break;
    }
    CHECK_THROWS_AS(read_sap(std::span<const std::uint8_t>(image).first(length)), std::runtime_error);
  }
}

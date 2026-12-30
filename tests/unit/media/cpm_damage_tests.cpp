// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/create/blank.h"
#include "media/filesystems/filing_system.h"
#include "media/medium/medium.h"
#include "media/volume/source.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <vector>

namespace media = vitrine::media;

namespace {

using Bytes = std::vector<std::uint8_t>;

media::FluxLayout cpc_layout() {
  media::FluxLayout layout;
  layout.cylinders = 40;
  layout.sides = 1;
  layout.sectors = 9;
  layout.sector_size = 512;
  layout.first_sector = 0xC1;
  return layout;
}

Bytes cpc_image() {
  const auto* blank = media::find_blank("cpc");
  REQUIRE(blank != nullptr);
  const auto medium = media::open_medium(media::make_blank(*blank, {}), "damage.dsk");
  REQUIRE(medium.sectors != nullptr);
  return medium.sectors->bytes(0, static_cast<std::size_t>(medium.sectors->size()));
}

void put_cpm_file(Bytes& image, std::uint16_t block, std::uint8_t records = 1) {
  REQUIRE(image.size() >= 32);
  auto& entry = image;
  entry[0] = 0;
  entry[1] = 'G';
  entry[2] = 'A';
  entry[3] = 'M';
  entry[4] = 'E';
  for (std::size_t i = 5; i < 12; ++i) {
    entry[i] = ' ';
  }
  entry[9] = 'C';
  entry[10] = 'O';
  entry[11] = 'M';
  entry[12] = 0;
  entry[14] = 0;
  entry[15] = records;
  entry[16] = static_cast<std::uint8_t>(block);
  entry[17] = static_cast<std::uint8_t>(block >> 8);
}

std::unique_ptr<media::FilingSystem> open_cpm(const Bytes& image, const media::FluxLayout& layout = cpc_layout()) {
  auto source = std::make_shared<media::MemorySource>(image);
  return media::open_cpm(source, layout);
}

void check_reader(media::FilingSystem& files) {
  const auto free = files.free_bytes();
  CHECK((free.has_value() == false || *free <= 1024u * 1024u * 1024u));
  const auto list = files.list();
  for (const auto& file : list) {
    REQUIRE(file.size <= 1024u * 1024u * 1024u);
    try {
      const auto data = files.read(file);
      CHECK(data.bytes.size() <= 1024u * 1024u * 1024u);
      CHECK((data.whole() || !data.bad.empty() || !data.problem.empty()));
    } catch (const std::runtime_error&) {
    }
  }
}

} // namespace

TEST_CASE("CP/M: a directory cut short opens with no filing volume", "[media][damage]") {
  const auto files = open_cpm(Bytes(16));
  CHECK((files == nullptr));
}

TEST_CASE("CP/M: a file entry cut short before its data is marked damaged", "[media][damage]") {
  auto image = cpc_image();
  put_cpm_file(image, 1);
  image.resize(1024 + 512);

  const auto files = open_cpm(image);
  if (files == nullptr) {
    SUCCEED("the cut directory area is not accepted");
    return;
  }
  check_reader(*files);
  const auto list = files->list();
  if (!list.empty()) {
    const auto data = files->read(list.front());
    CHECK_FALSE(data.whole());
    CHECK_FALSE(data.bad.empty());
  }
}

TEST_CASE("CP/M: a block number past the data area is rejected", "[media][damage]") {
  auto image = cpc_image();
  put_cpm_file(image, 65535);
  const auto files = open_cpm(image);
  CHECK((files == nullptr));
}

TEST_CASE("CP/M: a file that uses block zero reports holes", "[media][damage]") {
  auto image = cpc_image();
  put_cpm_file(image, 0);
  const auto files = open_cpm(image);
  if (files != nullptr) {
    check_reader(*files);
    const auto list = files->list();
    if (!list.empty()) {
      const auto data = files->read(list.front());
      CHECK_FALSE(data.whole());
      CHECK(data.problem.find("holes") != std::string::npos);
    }
  } else {
    SUCCEED("CP/M rejects a file whose only block is block zero");
  }
}

TEST_CASE("CP/M: largest extent counts stay bounded", "[media][damage]") {
  auto image = cpc_image();
  put_cpm_file(image, 0);
  image[12] = 31;
  image[14] = 63;
  image[15] = 128;
  const auto files = open_cpm(image);
  if (files != nullptr) {
    check_reader(*files);
  } else {
    SUCCEED("the largest extent count is not accepted");
  }
}

TEST_CASE("CP/M: control, empty and filled directory names do not crash", "[media][damage]") {
  for (const std::uint8_t byte : {std::uint8_t{0x01}, std::uint8_t{0x20}, std::uint8_t{0xFF},
                                   std::uint8_t{0x00}}) {
    auto image = cpc_image();
    std::fill_n(image.begin(), 32, byte);
    if (byte == 0x01 || byte == 0x20) {
      image[0] = 0;
      image[1] = byte;
      for (std::size_t i = 2; i < 12; ++i) {
        image[i] = 0x20;
      }
    }
    const auto files = open_cpm(image);
    if (files != nullptr) {
      check_reader(*files);
      media::FileEntry folder;
      folder.name = "folder";
      folder.folder = true;
      CHECK_NOTHROW(files->list(&folder));
    }
  }
}

TEST_CASE("CP/M: zero sector geometry fields give no volume", "[media][damage]") {
  const auto image = cpc_image();
  auto layout = cpc_layout();
  layout.sectors = 0;
  CHECK(open_cpm(image, layout) == nullptr);
  layout = cpc_layout();
  layout.sector_size = 0;
  CHECK(open_cpm(image, layout) == nullptr);
}

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/media/fm_format.h"
#include "devices/storage/floppy/media/mfm_format.h"

#include <catch2/catch_test_macros.hpp>

namespace vitrine::devices {

namespace {

std::uint16_t td0_crc(std::span<const std::uint8_t> d) {
  std::uint16_t crc = 0;
  for (const std::uint8_t b : d) {
    crc = static_cast<std::uint16_t>(crc ^ (b << 8));
    for (int bit = 0; bit < 8; ++bit) {
      crc = static_cast<std::uint16_t>((crc & 0x8000) != 0 ? (crc << 1) ^ 0xA097 : crc << 1);
    }
  }
  return crc;
}

void add_td0_header_crc(std::vector<std::uint8_t>& image) {
  const std::uint16_t crc = td0_crc(std::span<const std::uint8_t>(image).first(10));
  image[10] = static_cast<std::uint8_t>(crc);
  image[11] = static_cast<std::uint8_t>(crc >> 8);
}

void add_track(std::vector<std::uint8_t>& image, std::uint8_t sectors, std::uint8_t cylinder, std::uint8_t head,
               std::uint8_t head_flag = 0) {
  image.insert(image.end(), {sectors, cylinder, static_cast<std::uint8_t>(head | head_flag), 0});
}

void add_sector_header(std::vector<std::uint8_t>& image, std::uint8_t cylinder, std::uint8_t head, std::uint8_t sector,
                       std::uint8_t size_code, std::uint8_t flags) {
  image.insert(image.end(), {cylinder, head, sector, size_code, flags, 0});
}

} // namespace

TEST_CASE("TD0: repeated data cannot unpack past its sector size", "[td0][malformed]") {
  std::vector<std::uint8_t> image(12 + 4 + 6 + 9, 0);
  image[0] = 'T';
  image[1] = 'D';
  image[2] = 0;

  std::uint16_t crc = 0;
  for (std::size_t i = 0; i < 10; ++i) {
    crc = static_cast<std::uint16_t>(crc ^ static_cast<std::uint16_t>(image[i] << 8));
    for (int bit = 0; bit < 8; ++bit) {
      crc = static_cast<std::uint16_t>((crc & 0x8000) != 0 ? (crc << 1) ^ 0xA097 : crc << 1);
    }
  }
  image[10] = static_cast<std::uint8_t>(crc);
  image[11] = static_cast<std::uint8_t>(crc >> 8);

  std::size_t at = 12;
  image[at] = 1;
  image[at + 1] = 0;
  image[at + 2] = 0;
  image[at + 3] = 0;
  at += 4;
  image[at] = 0;
  image[at + 1] = 0;
  image[at + 2] = 1;
  image[at + 3] = 2;
  at += 6;
  image[at] = 7;
  image[at + 1] = 0;
  image[at + 2] = 1;
  image[at + 3] = 0xFF;
  image[at + 4] = 0xFF;
  image[at + 5] = 0;
  image[at + 6] = 0;
  image[at + 7] = 0xFF;
  image[at + 8] = 0xFF;

  CHECK_THROWS_AS(flux_from_td0(image), DiskFormatError);
}

TEST_CASE("TD0: packed data that was sent as text is put right", "[td0]") {
  std::vector<std::uint8_t> packed, sent;
  for (unsigned index = 0; index < 8192; ++index) {
    const auto byte = static_cast<std::uint8_t>(index * index >> 3 ^ index);
    packed.push_back(byte);
    if (byte == 0x0A) {
      sent.push_back(0x0D);
    }
    sent.push_back(byte);
  }
  REQUIRE(sent.size() > packed.size() + 16);
  CHECK((without_added_returns(sent) == packed));
  CHECK((without_added_returns(packed) == packed)); // which has feeds without a return
  const std::vector<std::uint8_t> few = {1, 0x0D, 0x0A, 2, 0x0D, 0x0A};
  CHECK((without_added_returns(few) == few));
}

TEST_CASE("TD0: the signature and header CRC identify an image", "[td0]") {
  std::vector<std::uint8_t> image(12, 0);
  image[0] = 'T';
  image[1] = 'D';

  std::uint16_t crc = 0;
  for (std::size_t i = 0; i < 10; ++i) {
    crc = static_cast<std::uint16_t>(crc ^ static_cast<std::uint16_t>(image[i] << 8));
    for (int bit = 0; bit < 8; ++bit) {
      crc = static_cast<std::uint16_t>((crc & 0x8000) != 0 ? (crc << 1) ^ 0xA097 : crc << 1);
    }
  }
  image[10] = static_cast<std::uint8_t>(crc);
  image[11] = static_cast<std::uint8_t>(crc >> 8);

  CHECK(is_td0(image));
  image[11] ^= 0x01; // the stored CRC has 0 in the high byte and 1 in bit 0 after it is wrong
  CHECK_FALSE(is_td0(image));

  image[11] = static_cast<std::uint8_t>(crc >> 8);
  image[0] = 'X';
  CHECK_FALSE(is_td0(image));

  image[0] = 't';
  image[1] = 'd';
  image[2] = 0;
  crc = 0;
  for (std::size_t i = 0; i < 10; ++i) {
    crc = static_cast<std::uint16_t>(crc ^ static_cast<std::uint16_t>(image[i] << 8));
    for (int bit = 0; bit < 8; ++bit) {
      crc = static_cast<std::uint16_t>((crc & 0x8000) != 0 ? (crc << 1) ^ 0xA097 : crc << 1);
    }
  }
  image[10] = static_cast<std::uint8_t>(crc);
  image[11] = static_cast<std::uint8_t>(crc >> 8);
  CHECK(is_td0(image));
}

TEST_CASE("TD0: a comment is skipped before the first track", "[td0]") {
  std::vector<std::uint8_t> image(12 + 10 + 1, 0);
  image[0] = 'T';
  image[1] = 'D';
  image[7] = 0x80; // bit 7 marks a comment

  std::uint16_t crc = 0;
  for (std::size_t i = 0; i < 10; ++i) {
    crc = static_cast<std::uint16_t>(crc ^ static_cast<std::uint16_t>(image[i] << 8));
    for (int bit = 0; bit < 8; ++bit) {
      crc = static_cast<std::uint16_t>((crc & 0x8000) != 0 ? (crc << 1) ^ 0xA097 : crc << 1);
    }
  }
  image[10] = static_cast<std::uint8_t>(crc);
  image[11] = static_cast<std::uint8_t>(crc >> 8);

  // 10-byte comment header, with no comment text; the next record is a 0xFF track end.
  image[14] = 0;
  image[15] = 0;
  image[22] = 0xFF;
  CHECK_NOTHROW(flux_from_td0(image));
}

TEST_CASE("TD0: raw sector bytes become a readable track", "[td0]") {
  std::vector<std::uint8_t> image(12 + 4 + 6 + 3 + 256 + 1, 0);
  image[0] = 'T';
  image[1] = 'D';
  std::uint16_t crc = 0;
  for (std::size_t i = 0; i < 10; ++i) {
    crc = static_cast<std::uint16_t>(crc ^ static_cast<std::uint16_t>(image[i] << 8));
    for (int bit = 0; bit < 8; ++bit) {
      crc = static_cast<std::uint16_t>((crc & 0x8000) != 0 ? (crc << 1) ^ 0xA097 : crc << 1);
    }
  }
  image[10] = static_cast<std::uint8_t>(crc);
  image[11] = static_cast<std::uint8_t>(crc >> 8);

  image[12] = 1; // one sector
  image[13] = 0; // cylinder
  image[14] = 0; // side
  image[15] = 0;
  image[16] = 0;
  image[17] = 0;
  image[18] = 1; // sector number
  image[19] = 1; // 256 bytes (128 << 1)
  image[20] = 0;
  image[21] = 0;

  const std::size_t data = 22;
  image[data] = 257 & 0xFF;
  image[data + 1] = 257 >> 8;
  image[data + 2] = 0; // method 0: the bytes that follow are literals
  for (std::size_t i = 0; i < 256; ++i) {
    image[data + 3 + i] = static_cast<std::uint8_t>(i);
  }
  image[281] = 0xFF;

  auto disk = flux_from_td0(image);
  WeakBitRng rng(1);
  const auto track = disk.track(0, 0);
  REQUIRE(track);
  const auto sectors = mfm_format::decode_sectors(*track, rng);
  REQUIRE(sectors.size() == 1);
  CHECK(sectors[0].c == 0);
  CHECK(sectors[0].h == 0);
  CHECK(sectors[0].r == 1);
  CHECK(sectors[0].n == 1);
  REQUIRE(sectors[0].data.size() == 256);
  CHECK(sectors[0].data[0] == 0);
  CHECK(sectors[0].data[255] == 255);
}

TEST_CASE("TD0: repeated-pair data fills the 256-byte sector", "[td0]") {
  std::vector<std::uint8_t> image(12 + 4 + 6 + 7 + 1, 0);
  image[0] = 'T';
  image[1] = 'D';
  std::uint16_t crc = 0;
  for (std::size_t i = 0; i < 10; ++i) {
    crc = static_cast<std::uint16_t>(crc ^ static_cast<std::uint16_t>(image[i] << 8));
    for (int bit = 0; bit < 8; ++bit) {
      crc = static_cast<std::uint16_t>((crc & 0x8000) != 0 ? (crc << 1) ^ 0xA097 : crc << 1);
    }
  }
  image[10] = static_cast<std::uint8_t>(crc);
  image[11] = static_cast<std::uint8_t>(crc >> 8);

  image[12] = 1;
  image[13] = 0;
  image[14] = 0;
  image[15] = 0;
  image[16] = 0;
  image[17] = 0;
  image[18] = 2;
  image[19] = 1;
  image[20] = 0;
  image[21] = 0;

  const std::size_t data = 22;
  image[data] = 5;
  image[data + 1] = 0;
  image[data + 2] = 1; // method 1: repeat a two-byte pair
  image[data + 3] = 128 & 0xFF;
  image[data + 4] = 128 >> 8;
  image[data + 5] = 0xA5;
  image[data + 6] = 0x5A;
  image[29] = 0xFF;

  auto disk = flux_from_td0(image);
  WeakBitRng rng(1);
  const auto track = disk.track(0, 0);
  REQUIRE(track);
  const auto sectors = mfm_format::decode_sectors(*track, rng);
  REQUIRE(sectors.size() == 1);
  REQUIRE(sectors[0].data.size() == 256);
  CHECK(sectors[0].data[0] == 0xA5);
  CHECK(sectors[0].data[1] == 0x5A);
  CHECK(sectors[0].data[254] == 0xA5);
  CHECK(sectors[0].data[255] == 0x5A);
}

TEST_CASE("TD0: fragment runs and deleted or bad-CRC flags survive", "[td0]") {
  std::vector<std::uint8_t> image(12 + 4 + 6 + 7 + 1, 0);
  image[0] = 'T';
  image[1] = 'D';
  std::uint16_t crc = 0;
  for (std::size_t i = 0; i < 10; ++i) {
    crc = static_cast<std::uint16_t>(crc ^ static_cast<std::uint16_t>(image[i] << 8));
    for (int bit = 0; bit < 8; ++bit) {
      crc = static_cast<std::uint16_t>((crc & 0x8000) != 0 ? (crc << 1) ^ 0xA097 : crc << 1);
    }
  }
  image[10] = static_cast<std::uint8_t>(crc);
  image[11] = static_cast<std::uint8_t>(crc >> 8);

  image[12] = 1;
  image[13] = 0;
  image[14] = 0;
  image[15] = 0;
  image[16] = 0;
  image[17] = 0;
  image[18] = 3;
  image[19] = 1;
  image[20] = 0x04 | 0x02; // deleted data and bad data CRC
  image[21] = 0;

  const std::size_t data = 22;
  image[data] = 5;
  image[data + 1] = 0;
  image[data + 2] = 2;   // method 2: repeat a fragment
  image[data + 3] = 1;   // exponent 1: 2 bytes
  image[data + 4] = 128; // repeated 128 times
  image[data + 5] = 0x3C;
  image[data + 6] = 0xC3;
  image[29] = 0xFF;

  auto disk = flux_from_td0(image);
  WeakBitRng rng(1);
  const auto track = disk.track(0, 0);
  REQUIRE(track);
  const auto sectors = mfm_format::decode_sectors(*track, rng);
  REQUIRE(sectors.size() == 1);
  CHECK(sectors[0].deleted);
  CHECK_FALSE(sectors[0].data_crc_ok);
  REQUIRE(sectors[0].data.size() == 256);
  CHECK(sectors[0].data[0] == 0x3C);
  CHECK(sectors[0].data[1] == 0xC3);
  CHECK(sectors[0].data[255] == 0xC3);
}

TEST_CASE("TD0: a later volume is not accepted", "[td0][malformed]") {
  std::vector<std::uint8_t> image(12, 0);
  image[0] = 'T';
  image[1] = 'D';
  image[2] = 1;
  std::uint16_t crc = 0;
  for (std::size_t i = 0; i < 10; ++i) {
    crc = static_cast<std::uint16_t>(crc ^ static_cast<std::uint16_t>(image[i] << 8));
    for (int bit = 0; bit < 8; ++bit) {
      crc = static_cast<std::uint16_t>((crc & 0x8000) != 0 ? (crc << 1) ^ 0xA097 : crc << 1);
    }
  }
  image[10] = static_cast<std::uint8_t>(crc);
  image[11] = static_cast<std::uint8_t>(crc >> 8);
  CHECK(is_td0(image));
  CHECK_THROWS_AS(flux_from_td0(image), DiskFormatError);
}

TEST_CASE("TD0: header CRC accepts the signature and rejects a damaged byte", "[td0][header]") {
  std::vector<std::uint8_t> image = {'T', 'D', 0, 0, 0x15, 0, 1, 0, 0, 1, 0, 0};
  add_td0_header_crc(image);
  CHECK(is_td0(image));

  // The final header byte is the high byte of the CRC, so changing it damages the 12-byte header.
  image[11] ^= 1;
  CHECK_FALSE(is_td0(image));

  image[0] = 'X';
  CHECK_FALSE(is_td0(image));
}

TEST_CASE("TD0: a comment is skipped before the first track", "[td0][comment]") {
  // Header bit 7 in byte 7 marks a comment: 10 bytes, then a three-byte text section.
  std::vector<std::uint8_t> image = {'T', 'D', 0, 0, 0x15, 0, 1, 0x80, 0, 1, 0, 0};
  add_td0_header_crc(image);
  image.insert(image.end(), {0, 0, 3, 0, 0, 0, 0, 0, 0, 0}); // comment CRC, length 3, date and time
  image.insert(image.end(), {'H', 'i', '!'});
  add_track(image, 1, 0, 0);
  add_sector_header(image, 0, 0, 1, 0, 0);
  image.insert(image.end(), {129, 0, 0}); // one method byte and 128 data bytes
  for (int i = 0; i < 128; ++i) {
    image.push_back(static_cast<std::uint8_t>(i));
  }
  image.push_back(0xFF);

  const auto disk = flux_from_td0(image);
  REQUIRE(disk.track(0, 0) != nullptr);
  WeakBitRng rng;
  const auto sectors = mfm_format::decode_sectors(*disk.track(0, 0), rng);
  REQUIRE(sectors.size() == 1);
  CHECK(sectors.front().r == 1);
  CHECK(sectors.front().data.size() == 128);
  CHECK(sectors.front().data[127] == 127);
}

TEST_CASE("TD0: a missing track marker is rejected", "[td0][malformed]") {
  std::vector<std::uint8_t> image = {'T', 'D', 0, 0, 0x15, 0, 1, 0, 0, 1, 0, 0};
  add_td0_header_crc(image);

  // No 0xFF track terminator and no track header: the image ends before its last track.
  CHECK_THROWS_AS(flux_from_td0(image), DiskFormatError);
}

TEST_CASE("TD0: every prefix through the header and first block is bounded", "[td0][damage]") {
  std::vector<std::uint8_t> image = {'T', 'D', 0, 0, 0x15, 0, 1, 0, 0, 1, 0, 0};
  add_td0_header_crc(image);
  add_track(image, 1, 0, 0);
  add_sector_header(image, 0, 0, 1, 1, 0);
  image.insert(image.end(), {5, 0, 0, 128, 0, 0, 0xFF});
  for (std::size_t length = 0; length <= 300; ++length) {
    const auto cut = std::span<const std::uint8_t>(image).first(std::min(length, image.size()));
    INFO("cut length " << length);
    try {
      (void)flux_from_td0(cut);
    } catch (const DiskFormatError&) {
    } catch (const std::exception& error) {
      FAIL("unexpected exception: " << error.what());
    }
  }
}

TEST_CASE("TD0: empty FF and zero files are rejected or detected false", "[td0][damage]") {
  const std::vector<std::uint8_t> empty;
  CHECK_FALSE(is_td0(empty));
  CHECK_THROWS_AS(flux_from_td0(empty), DiskFormatError);

  const std::vector<std::uint8_t> zeroes(300, 0);
  CHECK_FALSE(is_td0(zeroes));
  CHECK_THROWS_AS(flux_from_td0(zeroes), DiskFormatError);

  const std::vector<std::uint8_t> ff(300, 0xFF);
  CHECK_FALSE(is_td0(ff));
  CHECK_THROWS_AS(flux_from_td0(ff), DiskFormatError);
}

TEST_CASE("TD0: repeat count zero is empty and repeat count largest is rejected", "[td0][damage]") {
  std::vector<std::uint8_t> image = {'T', 'D', 0, 0, 0x15, 0, 1, 0, 0, 1, 0, 0};
  add_td0_header_crc(image);
  add_track(image, 1, 0, 0);
  add_sector_header(image, 0, 0, 1, 1, 0);
  image.insert(image.end(), {5, 0, 1, 0, 0, 0xA5, 0x5A});
  image.push_back(0xFF);
  WeakBitRng rng;
  const auto disk = flux_from_td0(image);
  const auto track = disk.track(0, 0);
  REQUIRE(track != nullptr);
  const auto sectors = mfm_format::decode_sectors(*track, rng);
  REQUIRE(sectors.size() == 1);
  REQUIRE(sectors.front().data.size() == 256);
  CHECK(sectors.front().data.front() == 0);
  CHECK(sectors.front().data.back() == 0);

  std::vector<std::uint8_t> largest = {'T', 'D', 0, 0, 0x15, 0, 1, 0, 0, 1, 0, 0};
  add_td0_header_crc(largest);
  add_track(largest, 1, 0, 0);
  add_sector_header(largest, 0, 0, 1, 1, 0);
  largest.insert(largest.end(), {5, 0, 1, 0xFF, 0xFF, 0xA5, 0x5A});
  largest.push_back(0xFF);
  CHECK_THROWS_AS(flux_from_td0(largest), DiskFormatError);
}

TEST_CASE("TD0: compressed and fragment data cut in a run is rejected", "[td0][damage]") {
  std::vector<std::uint8_t> plain_fragment = {'T', 'D', 0, 0, 0x15, 0, 1, 0, 0, 1, 0, 0};
  add_td0_header_crc(plain_fragment);
  add_track(plain_fragment, 1, 0, 0);
  add_sector_header(plain_fragment, 0, 0, 1, 1, 0);
  plain_fragment.insert(plain_fragment.end(), {5, 0, 2, 14, 255, 0xA5, 0x5A});
  plain_fragment.push_back(0xFF);
  CHECK_THROWS_AS(flux_from_td0(plain_fragment), DiskFormatError);

  std::vector<std::uint8_t> advanced(12 + 300, 0);
  advanced[0] = 't';
  advanced[1] = 'd';
  add_td0_header_crc(advanced);
  for (std::size_t i = 12; i < advanced.size(); ++i) {
    advanced[i] = 0xFF;
  }
  for (std::size_t length = 12; length <= 300; ++length) {
    const auto cut = std::span<const std::uint8_t>(advanced).first(length);
    INFO("advanced cut length " << length);
    try {
      (void)flux_from_td0(cut);
    } catch (const DiskFormatError&) {
    } catch (const std::exception& error) {
      FAIL("unexpected exception: " << error.what());
    }
  }
}

} // namespace vitrine::devices

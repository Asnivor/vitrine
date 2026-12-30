// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/atarist/st.h"
#include "devices/storage/floppy/media/mfm_format.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <stdexcept>
#include <vector>

namespace vitrine::devices {
TEST_CASE("Pasti track bounds and fuzzy data cells", "[atarist]") {
  std::vector<std::uint8_t> data(16 + 16 + 16 + 256);
  data[0] = 'R';
  data[1] = 'S';
  data[2] = 'Y';
  data[4] = 3;
  data[10] = 1;
  data[16] = 32;
  data[17] = 1;
  data[20] = 128;
  data[24] = 1;
  data[26] = 1;
  data[39] = 16; // 4096 microseconds
  data[46] = 0x80;
  std::fill_n(data.begin() + 48, 128, 0xff);
  data[48] = 0x7f;
  const auto disc = load_st(data);
  REQUIRE(disc.disk.write_protected);
  const auto track = disc.disk.track(0, 0);
  REQUIRE(track != nullptr);
  int count = 0;
  for (int i = 0; i < track->cell_count(); ++i) {
    if (track->weak(i)) {
      ++count;
    }
  }
  CHECK(count == 1);
  constexpr int kBody = 44 * 16; // ID through data mark, in cells
  const auto* timing = track->field_timing(kBody);
  REQUIRE(timing != nullptr);
  CHECK(timing->nanoseconds.back() == 4'096'000);
  data[11] = 2;
  data[46] |= 1;
  data[16] += 20; // four-byte table header and eight big-endian counts
  data.resize(data.size() + 20);
  data[308] = 127;
  data[309] = 1;
  const auto variable = load_st(data);
  const auto* blocks = variable.disk.track(0, 0)->field_timing(kBody);
  REQUIRE(blocks != nullptr);
  REQUIRE(blocks->nanoseconds.size() == 129);
  CHECK(blocks->nanoseconds[16] == ((127 * 256 + 1) * 32 + 28) * 125);
  --data[16];
  data.pop_back();
  CHECK_THROWS_AS(load_st(data), DiskFormatError);
}

TEST_CASE("A Pasti sector hidden half a cell out of step inside another", "[atarist]") {
  // As Turrican's: sector 16's heading is part of sector 0's data, and its data mark is made of what sector 0 has as
  // data bits. Each reads as the image has it.
  std::vector<std::uint8_t> outer(256), inner(128);
  const std::array<std::uint8_t, 10> id = {0xa1, 0xa1, 0xa1, 0xfe, 7, 0, 16, 0, 0x12, 0x34};
  std::ranges::copy(id, outer.begin() + 16);
  std::fill_n(outer.begin() + 26, 22, 0x4e);
  std::fill_n(outer.begin() + 48, 11, 0xff);
  std::ranges::copy(std::array<std::uint8_t, 5>{0xfe, 0x14, 0x14, 0x14, 0}, outer.begin() + 59);
  std::fill_n(outer.begin() + 64, 16, 0xff);
  for (std::size_t i = 80; i < outer.size(); ++i) {
    outer[i] = static_cast<std::uint8_t>(i * 29);
  }
  for (std::size_t i = 16; i < inner.size(); ++i) {
    inner[i] = static_cast<std::uint8_t>(i * 53);
  }
  std::vector<std::uint8_t> data(16 + 16 + 2 * 16);
  std::ranges::copy(std::array<std::uint8_t, 5>{'R', 'S', 'Y', 0, 3}, data.begin());
  data[10] = 1;
  data[16] = static_cast<std::uint8_t>((16 + 32 + 384) & 255);
  data[17] = (16 + 32 + 384) >> 8;
  data[24] = 2;
  data[26] = 1;
  data[30] = 7;
  const auto sector = [&](std::size_t at, int offset, int position, std::uint8_t r, std::uint8_t n) {
    data[at] = static_cast<std::uint8_t>(offset);
    data[at + 1] = static_cast<std::uint8_t>(offset >> 8);
    data[at + 4] = static_cast<std::uint8_t>(position);
    data[at + 5] = static_cast<std::uint8_t>(position >> 8);
    data[at + 8] = 7;
    data[at + 10] = r;
    data[at + 11] = n;
    data[at + 12] = 0x12;
    data[at + 13] = 0x34;
    data[at + 14] = 8; // its CRC is wrong
  };
  sector(32, 0, 4000, 0, 1);
  sector(48, 256, 4510, 16, 0); // two bits short, as recorded positions are
  data.insert(data.end(), outer.begin(), outer.end());
  data.insert(data.end(), inner.begin(), inner.end());
  const auto disc = load_st(data);
  const auto track = disc.disk.track(7, 0);
  REQUIRE(track != nullptr);
  WeakBitRng rng;
  MfmTrackReader reader(*track, rng);
  int at = 0, a1 = 0, start = 0;
  std::uint8_t mark = 0;
  REQUIRE(reader.find_address_mark(at, mark, a1, start));
  CHECK(mark == 0xfe);
  REQUIRE(reader.find_address_mark(at, mark, a1, start));
  CHECK(mark == 0xfb);
  int outer_data = at;
  CHECK(reader.read_bytes(outer_data, 256) == outer);
  REQUIRE(reader.find_address_mark(at, mark, a1, start));
  CHECK(mark == 0xfe);
  CHECK(reader.read_bytes(at, 4) == std::vector<std::uint8_t>{7, 0, 16, 0});
  REQUIRE(reader.find_address_mark(at, mark, a1, start));
  CHECK(mark == 0xfb);
  CHECK(reader.read_bytes(at, 128) == inner);
}

TEST_CASE("MSA run coding and sector write-back", "[atarist]") {
  std::vector<std::uint8_t> bytes{0x0e, 0x0f, 0, 9, 0, 0, 0, 0, 0, 0, 0, 4, 0xe5, 0x42, 0x12, 0};
  auto disc = load_st(bytes);
  const auto unpacked = write_st(disc);
  REQUIRE(unpacked.size() == 12 + 9 * 512);
  CHECK(unpacked.back() == 0x42);
  CHECK(write_st(load_st(unpacked)) == unpacked);
  bytes.back() = 1;
  CHECK_THROWS_AS(load_st(bytes), DiskFormatError);
}

TEST_CASE("A raw image of an odd size without a parameter block is measured by its length", "[atarist]") {
  std::vector<std::uint8_t> image(79 * 10 * 512); // one side of ten sectors
  image[24] = 0x4E;                               // no count of sectors
  image[26] = 0x75;
  image.back() = 0x42;
  CHECK(write_st(load_st(image)) == image);
  CHECK_THROWS_AS(load_st(std::vector<std::uint8_t>(79 * 10 * 512 + 512)), DiskFormatError);
}

TEST_CASE("A program's own disc, of either density", "[atarist]") {
  std::vector<std::uint8_t> program(800 * 1024);
  program[0] = 0x60;
  program[1] = 0x1a;
  program.back() = 0x42;
  CHECK_THROWS_AS(st_program_disc(program), DiskFormatError);
  const auto image = st_program_disc(program, true);
  REQUIRE(image.size() == 1474560);
  CHECK(image[24] == 18);
  CHECK(image[10240 + program.size() - 1] == 0x42);
  CHECK(write_st(load_st(image)) == image);
  // the file's chain: cluster 3 to the last, in twelve bits each
  const auto next = [&](std::size_t cluster) {
    const auto pair = image[512 + cluster * 3 / 2] | image[513 + cluster * 3 / 2] << 8;
    return (cluster & 1) == 0 ? pair & 0xfff : pair >> 4;
  };
  int length = 1;
  std::size_t at = 3;
  for (; next(at) != 0xfff && length < 2000; ++length) {
    at = static_cast<std::size_t>(next(at));
  }
  CHECK(length == 800);
  program.resize(600);
  CHECK(st_program_disc(program).size() == 737280);
}

TEST_CASE("A DIM header gives the 32-byte header and normal double-density layout", "[atarist]") {
  std::vector<std::uint8_t> image(737280 + 32);
  std::ranges::copy(std::array<std::uint8_t, 4>{0x42, 0x42, 'X', 'X'}, image.begin());
  image.back() = 0x42;
  const auto disc = load_st(image);
  CHECK(disc.geometry.cylinders == 80);
  CHECK(disc.geometry.heads == 2);
  CHECK(disc.geometry.sectors_per_track == 9);
  CHECK(disc.extension.empty());
  CHECK_THROWS_AS(write_st(disc), DiskFormatError);
}

TEST_CASE("MSA rejects a reversed cylinder range", "[atarist]") {
  // MSA: sectors 9, one head, first cylinder 1, last cylinder 0.
  std::vector<std::uint8_t> bytes{0x0e, 0x0f, 0, 9, 0, 0, 0, 1, 0, 0};
  CHECK_THROWS_AS(load_st(bytes), DiskFormatError);
}

TEST_CASE("MSA rejects an empty RLE run and a run beyond its track", "[atarist]") {
  // The first track is 512 bytes; E5 42 count 0 is invalid.
  std::vector<std::uint8_t> empty_count{0x0e, 0x0f, 0, 9, 0, 0, 0, 0, 0, 0, 0, 0, 0, 4, 0xe5, 0x42, 0, 0};
  CHECK_THROWS_AS(load_st(empty_count), DiskFormatError);

  // Count 513 at E5 42 would cross the track's 512-byte limit.
  std::vector<std::uint8_t> too_long{0x0e, 0x0f, 0, 9, 0, 0, 0, 0, 0, 0, 0, 0, 0, 4, 0xe5, 0x42, 2, 1};
  CHECK_THROWS_AS(load_st(too_long), DiskFormatError);
}

TEST_CASE("A 77-cylinder raw disc is measured from its ten-sector one-side length", "[atarist]") {
  std::vector<std::uint8_t> image(77 * 10 * 512);
  image.back() = 0x42;
  const auto disc = load_st(image);
  CHECK(disc.geometry.cylinders == 77);
  CHECK(disc.geometry.heads == 1);
  CHECK(disc.geometry.sectors_per_track == 10);
  CHECK(write_st(disc) == image);
}

TEST_CASE("ST and MSA prefixes give a usable result or a format error", "[atarist][damage]") {
  std::vector<std::uint8_t> data(300, 0);
  for (std::size_t length = 0; length <= data.size(); ++length) {
    try {
      const auto disc = load_st(std::span<const std::uint8_t>(data.data(), length));
      CHECK(disc.disk.cylinders() >= 0);
    } catch (const DiskFormatError&) {
    } catch (const std::bad_alloc&) {
      FAIL("A cut ST or MSA file asked for bad_alloc.");
    } catch (const std::length_error&) {
      FAIL("A cut ST or MSA file asked for length_error.");
    } catch (const std::out_of_range&) {
      FAIL("A cut ST or MSA file asked for out_of_range.");
    }
  }
}

TEST_CASE("Pasti block offsets and sector sizes stay within the file", "[atarist][damage]") {
  std::vector<std::uint8_t> data(16 + 16 + 128, 0);
  data[0] = 'R';
  data[1] = 'S';
  data[2] = 'Y';
  data[4] = 3;
  data[10] = 1;
  data[16] = 144;
  data[17] = 0;
  data[24] = 1;
  data[26] = 1;

  for (const std::uint32_t offset : {0u, 1u, 16u, 128u, 0xfffffffcu, 0xffffffffu}) {
    data[32] = static_cast<std::uint8_t>(offset);
    data[33] = static_cast<std::uint8_t>(offset >> 8);
    data[34] = static_cast<std::uint8_t>(offset >> 16);
    data[35] = static_cast<std::uint8_t>(offset >> 24);
    try {
      const auto disc = load_st(data);
      CHECK(disc.disk.cylinders() >= 0);
    } catch (const DiskFormatError&) {
    } catch (const std::bad_alloc&) {
      FAIL("A Pasti block offset asked for bad_alloc.");
    } catch (const std::length_error&) {
      FAIL("A Pasti block offset asked for length_error.");
    } catch (const std::out_of_range&) {
      FAIL("A Pasti block offset asked for out_of_range.");
    }
  }
}

TEST_CASE("MSA extreme words and cut compressed runs are rejected safely", "[atarist][damage]") {
  std::vector<std::uint8_t> zero_words{0x0e, 0x0f, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
  CHECK_THROWS_AS(load_st(zero_words), DiskFormatError);

  std::vector<std::uint8_t> max_words{0x0e, 0x0f, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0};
  CHECK_THROWS_AS(load_st(max_words), DiskFormatError);

  std::vector<std::uint8_t> run{0x0e, 0x0f, 0, 9, 0, 0, 0, 0, 0, 0, 0, 0, 0, 4, 0xe5, 0x42};
  for (std::size_t length = 0; length <= run.size(); ++length) {
    try {
      const auto disc = load_st(std::span<const std::uint8_t>(run.data(), length));
      CHECK(disc.disk.cylinders() >= 0);
    } catch (const DiskFormatError&) {
    } catch (const std::bad_alloc&) {
      FAIL("A cut MSA run asked for bad_alloc.");
    } catch (const std::length_error&) {
      FAIL("A cut MSA run asked for length_error.");
    } catch (const std::out_of_range&) {
      FAIL("A cut MSA run asked for out_of_range.");
    }
  }
}

TEST_CASE("Empty, all-zero and all-FF raw Atari files are rejected", "[atarist][damage]") {
  CHECK_THROWS_AS(load_st(std::vector<std::uint8_t>{}), DiskFormatError);
  CHECK_THROWS_AS(load_st(std::vector<std::uint8_t>(300, 0)), DiskFormatError);
  CHECK_THROWS_AS(load_st(std::vector<std::uint8_t>(300, 0xff)), DiskFormatError);
}
} // namespace vitrine::devices

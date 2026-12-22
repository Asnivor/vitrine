// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/atarist/st.h"

#include <catch2/catch_test_macros.hpp>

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
} // namespace vitrine::devices

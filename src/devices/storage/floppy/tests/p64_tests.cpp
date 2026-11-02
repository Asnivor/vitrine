// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// P64 (formats/p64): pulses survive the range coding, written and read back; a damaged image is refused; a D64's
// disk turned into pulses and read back through the 1541's read logic gives every sector back, on both sides of a
// D71.

#include "devices/storage/floppy/formats/p64/p64.h"
#include "devices/storage/floppy/media/gcr_disk.h"

#include <catch2/catch_test_macros.hpp>

#include <vector>

using namespace vitrine;
using namespace vitrine::devices;

namespace {

std::vector<std::uint8_t> patterned_d64(std::size_t sectors) {
  std::vector<std::uint8_t> d(sectors * 256);
  for (std::size_t i = 0; i < d.size(); ++i) {
    d[i] = static_cast<std::uint8_t>((i / 256) * 7 + i * 13);
  }
  return d;
}

} // namespace

TEST_CASE("P64: pulses survive the range coding", "[floppy][p64]") {
  P64Image image;
  image.write_protected = true;
  // runs of equal spacing (no new delta coded), changing strengths, a pulse past the revolution (wraps), and one
  // put twice (the second strength kept)
  for (std::uint32_t i = 0; i < 2000; ++i) {
    image.add_pulse(0, 2, 100 + i * 52 + (i % 17 == 0 ? 3 : 0), i % 5 == 0 ? 0x90000000u : 0xFFFFFFFFu);
  }
  image.add_pulse(0, 36, P64Image::kRotation + 10, 0xFFFFFFFFu);
  image.add_pulse(0, 36, 500, 0x12345678u);
  image.add_pulse(0, 36, 500, 0xFFFFFFFFu);
  const auto file = write_p64(image);
  REQUIRE(is_p64(file));
  const auto back = parse_p64(file);
  CHECK(back.write_protected);
  CHECK(back.sides == 1);
  for (int ht = P64Image::kFirstHalfTrack; ht <= P64Image::kLastHalfTrack; ++ht) {
    const auto& a = image.tracks[0][static_cast<std::size_t>(ht)];
    const auto& b = back.tracks[0][static_cast<std::size_t>(ht)];
    INFO("half-track " << ht);
    REQUIRE(a.size() == b.size());
    for (std::size_t i = 0; i < a.size(); ++i) {
      CHECK(a[i].position == b[i].position);
      CHECK(a[i].strength == b[i].strength);
    }
  }
  const auto& t36 = back.tracks[0][36];
  REQUIRE(t36.size() == 2);
  CHECK(t36[0].position == 10);
  CHECK(t36[1].position == 500);
  CHECK(t36[1].strength == 0xFFFFFFFFu);
}

TEST_CASE("P64: a damaged image is refused", "[floppy][p64]") {
  P64Image image;
  image.add_pulse(0, 2, 1000, 0xFFFFFFFFu);
  auto file = write_p64(image);
  file[40] ^= 0x01;  // inside the chunks: the image's checksum no longer matches
  CHECK_THROWS_AS(parse_p64(file), GcrFormatError);
  std::vector<std::uint8_t> other(64, 0);
  CHECK(!is_p64(other));
  CHECK_THROWS_AS(load_p64(other), GcrFormatError);
}

TEST_CASE("P64: a D64's disk through pulses and the 1541's read logic gives every sector back", "[floppy][p64]") {
  const auto d64 = patterned_d64(683);
  const auto disk = load_d64(d64);
  const auto file = to_p64(disk);
  const auto back = load_p64(file);
  CHECK(!back.double_sided);
  // each track the length the 1541 wrote it, give or take the bit at the revolution's end
  for (int track = 1; track <= 35; ++track) {
    const auto& a = disk.tracks[static_cast<std::size_t>((track - 1) * 2)];
    const auto& b = back.tracks[static_cast<std::size_t>((track - 1) * 2)];
    INFO("track " << track);
    CHECK(b.zone == a.zone);
    CHECK(b.bit_count + 8 >= a.bit_count);
    CHECK(b.bit_count <= a.bit_count + 8);
  }
  CHECK(back.tracks[1].bit_count == 0);  // the half-tracks between: nothing there
  CHECK(to_d64(back) == d64);
}

TEST_CASE("P64: both sides of a D71's disk come back", "[floppy][p64]") {
  const auto d71 = patterned_d64(1366);
  const auto disk = load_d64(d71);
  REQUIRE(disk.double_sided);
  const auto back = load_p64(to_p64(disk));
  CHECK(back.double_sided);
  CHECK(to_d71(back) == d71);
}

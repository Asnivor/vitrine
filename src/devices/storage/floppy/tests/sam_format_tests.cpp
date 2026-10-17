// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// SAM Coupé disk images (formats/sam): SAD (plain and gzipped) and SDF become flux disks whose
// sectors read back as written, with SDF's CRC errors, deleted data and missing data fields kept;
// and a TOSEC SAD (local) reads as a SAM disk.

#include "devices/storage/floppy/formats/sam/sam_formats.h"
#include "devices/storage/floppy/media/mfm_format.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

using namespace vitrine::devices;

namespace {

std::uint8_t fill(int c, int h, int s, int i) { return static_cast<std::uint8_t>(c * 7 + h * 31 + s * 13 + i); }

std::vector<std::uint8_t> make_sad(int heads, int cyls, int sectors, int size) {
  std::vector<std::uint8_t> d;
  for (const char ch : std::string("Aley's disk backup")) {
    d.push_back(static_cast<std::uint8_t>(ch));
  }
  d.push_back(static_cast<std::uint8_t>(heads));
  d.push_back(static_cast<std::uint8_t>(cyls));
  d.push_back(static_cast<std::uint8_t>(sectors));
  d.push_back(static_cast<std::uint8_t>(size / 64));
  for (int h = 0; h < heads; ++h) {  // side by side
    for (int c = 0; c < cyls; ++c) {
      for (int s = 0; s < sectors; ++s) {
        for (int i = 0; i < size; ++i) {
          d.push_back(fill(c, h, s, i));
        }
      }
    }
  }
  return d;
}

// A gzip member of stored (uncompressed) deflate blocks; the trailer's CRC isn't checked on reading.
std::vector<std::uint8_t> gzip_stored(const std::vector<std::uint8_t>& in) {
  std::vector<std::uint8_t> out{0x1F, 0x8B, 8, 0, 0, 0, 0, 0, 0, 0xFF};
  std::size_t at = 0;
  do {
    const auto n = std::min<std::size_t>(65535, in.size() - at);
    const bool last = at + n == in.size();
    out.push_back(last ? 1 : 0);
    out.push_back(static_cast<std::uint8_t>(n & 0xFF));
    out.push_back(static_cast<std::uint8_t>(n >> 8));
    out.push_back(static_cast<std::uint8_t>(~n & 0xFF));
    out.push_back(static_cast<std::uint8_t>((~n >> 8) & 0xFF));
    out.insert(out.end(), in.begin() + static_cast<std::ptrdiff_t>(at), in.begin() + static_cast<std::ptrdiff_t>(at + n));
    at += n;
  } while (at < in.size());
  for (int i = 0; i < 4; ++i) {
    out.push_back(0);  // CRC32 (unchecked)
  }
  for (int i = 0; i < 4; ++i) {
    out.push_back(static_cast<std::uint8_t>(in.size() >> (8 * i)));
  }
  return out;
}

void check_sad(const FluxDisk& disk, int heads, int cyls, int sectors, int size) {
  WeakBitRng rng;
  for (int h = 0; h < heads; ++h) {
    for (int c = 0; c < cyls; ++c) {
      const auto track = disk.track(c, h);
      REQUIRE(track);
      const auto found = mfm_format::decode_sectors(*track, rng);
      REQUIRE(found.size() == static_cast<std::size_t>(sectors));
      for (const auto& s : found) {
        INFO("c" << c << " h" << h << " r" << int(s.r));
        CHECK(s.c == c);
        CHECK(s.h == h);
        CHECK(s.data_crc_ok);
        REQUIRE(s.data.size() == static_cast<std::size_t>(size));
        for (int i = 0; i < size; i += 37) {
          CHECK(s.data[static_cast<std::size_t>(i)] == fill(c, h, s.r - 1, i));
        }
      }
    }
  }
}

} // namespace

TEST_CASE("SAM formats: a SAD image's sectors read back from its flux disk", "[floppy][sam]") {
  const auto sad = make_sad(2, 80, 10, 512);
  REQUIRE(sad.size() == 819222);
  REQUIRE(is_sad(sad));
  check_sad(flux_from_sad(sad), 2, 80, 10, 512);
}

TEST_CASE("SAM formats: a gzipped (version 2) SAD reads the same, and other geometries fit a track", "[floppy][sam]") {
  const auto sad = make_sad(1, 4, 18, 256);
  const auto gz = gzip_stored(sad);
  REQUIRE(gunzip(gz) == sad);
  REQUIRE(is_sad(gz));
  check_sad(flux_from_sad(gz), 1, 4, 18, 256);
  CHECK_FALSE(is_sad(std::vector<std::uint8_t>(100, 0x41)));
  CHECK(gunzip(sad).empty());
}

TEST_CASE("SAM formats: SDF tracks keep their IDs, CRC errors, deleted data and missing data fields", "[floppy][sam]") {
  std::vector<std::uint8_t> sdf(80u * 2u * 6144u, 0);
  // cylinder 3, side 1: four sectors, the second with a data CRC error, the third deleted, the
  // fourth an ID with no data field
  auto* t = sdf.data() + (3 * 2 + 1) * 6144;
  t[0] = 4;
  std::size_t at = 1;
  const std::uint8_t data_status[4] = {0x00, 0x08, 0x20, 0x10};
  for (int i = 0; i < 4; ++i) {
    t[at] = 0;
    t[at + 1] = data_status[i];
    t[at + 2] = 3;
    t[at + 3] = 1;
    t[at + 4] = static_cast<std::uint8_t>(i + 1);
    t[at + 5] = 2;  // 512 bytes
    at += 8;
    for (int b = 0; b < 512; ++b) {
      t[at + static_cast<std::size_t>(b)] = static_cast<std::uint8_t>(b ^ i);
    }
    at += 512;
  }
  REQUIRE(is_sdf_size(sdf));
  const auto disk = flux_from_sdf(sdf);
  WeakBitRng rng;
  const auto found = mfm_format::decode_sectors(*disk.track(3, 1), rng);
  // the decoders list sectors that have data; the fourth is an ID alone
  REQUIRE(found.size() == 3);
  CHECK(found[0].data_crc_ok);
  CHECK(found[0].data[5] == (5 ^ 0));
  CHECK_FALSE(found[1].data_crc_ok);
  CHECK(found[2].deleted);
  CHECK(found[2].data_crc_ok);
  // ...and the track holds four IDs, the last with no data mark after it
  MfmTrackReader reader(*disk.track(3, 1), rng);
  int pos = 0, ids = 0, data_marks = 0;
  std::uint8_t mark = 0;
  int a1 = 0, start = 0;
  std::vector<int> seen;
  while (reader.find_address_mark(pos, mark, a1, start)) {
    if (std::find(seen.begin(), seen.end(), start) != seen.end()) {
      break;  // round again
    }
    seen.push_back(start);
    (mark == 0xFE ? ids : data_marks) += 1;
  }
  CHECK(ids == 4);
  CHECK(data_marks == 3);
  // an empty track stays empty
  CHECK(mfm_format::decode_sectors(*disk.track(0, 0), rng).empty());
}

TEST_CASE("SAM formats: a TOSEC SAD (Batz'n'Ball) reads as a SAM disk (local)", "[floppy][sam][local]") {
  const auto path = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/samcoupe/tosec/x/Batz'n'Ball (1992)(Revelation).sad";
  if (!std::filesystem::exists(path)) {
    SKIP("Batz'n'Ball's SAD not in tests/data/local/samcoupe/tosec/x");
  }
  std::ifstream in(path, std::ios::binary);
  const std::vector<std::uint8_t> d((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  REQUIRE(is_sad(d));
  const auto disk = flux_from_sad(d);
  WeakBitRng rng;
  // track 4, sector 1 is the boot sector: a bootable SAM disk has "BOOT" at offset 256 (the ROM
  // ignores bit 7: here the T has it set)
  const auto found = mfm_format::decode_sectors(*disk.track(4, 0), rng);
  REQUIRE(found.size() == 10);
  const auto& boot = found[0];
  REQUIRE(boot.r == 1);
  std::string sig;
  for (int i = 0; i < 4; ++i) {
    sig.push_back(static_cast<char>(boot.data[static_cast<std::size_t>(256 + i)] & 0x7F));
  }
  CHECK(sig == "BOOT");
}

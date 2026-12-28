// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "common/compress.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/sam/sam_formats.h"
#include "devices/storage/floppy/media/mfm_format.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstring>
#include <new>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::devices {
namespace {

std::vector<std::uint8_t> make_sad(int heads, int cylinders, int sectors, int size) {
  std::vector<std::uint8_t> image;
  for (char c : std::string("Aley's disk backup")) {
    image.push_back(static_cast<std::uint8_t>(c));
  }
  image.insert(image.end(), {static_cast<std::uint8_t>(heads), static_cast<std::uint8_t>(cylinders),
                             static_cast<std::uint8_t>(sectors), static_cast<std::uint8_t>(size / 64)});
  for (int h = 0; h < heads; ++h) {
    for (int c = 0; c < cylinders; ++c) {
      for (int s = 0; s < sectors; ++s) {
        for (int i = 0; i < size; ++i) {
          image.push_back(static_cast<std::uint8_t>(c * 7 + h * 31 + s * 13 + i));
        }
      }
    }
  }
  return image;
}

// A gzip stream with one stored DEFLATE block and an unchecked zero CRC/trailer.
std::vector<std::uint8_t> gzip_stored(const std::vector<std::uint8_t>& in) {
  std::vector<std::uint8_t> out{0x1f, 0x8b, 8, 0, 0, 0, 0, 0, 0, 0xff};
  out.push_back(1);
  out.push_back(static_cast<std::uint8_t>(in.size()));
  out.push_back(static_cast<std::uint8_t>(in.size() >> 8));
  out.push_back(static_cast<std::uint8_t>(~in.size()));
  out.push_back(static_cast<std::uint8_t>(~in.size() >> 8));
  out.insert(out.end(), in.begin(), in.end());
  for (int i = 0; i < 4; ++i) {
    out.push_back(0); // CRC32 is not checked by the reader
  }
  for (int i = 0; i < 4; ++i) {
    out.push_back(static_cast<std::uint8_t>(in.size() >> (8 * i)));
  }
  return out;
}

} // namespace

TEST_CASE("SAM formats: SAD plain and gzipped images decode side by side", "[sam][floppy]") {
  const auto sad = make_sad(2, 3, 4, 256);
  REQUIRE(sad.size() == 22 + 2u * 3u * 4u * 256u);
  REQUIRE(is_sad(sad));
  const auto disk = flux_from_sad(sad);
  WeakBitRng rng;
  const auto track = mfm_format::decode_sectors(*disk.track(2, 1), rng);
  REQUIRE(track.size() == 4);
  CHECK(track.front().c == 2);
  CHECK(track.front().h == 1);
  CHECK(track.front().r == 1);
  CHECK(track.back().r == 4);
  CHECK(track.back().data[5] == static_cast<std::uint8_t>(2 * 7 + 31 + 3 * 13 + 5));

  const auto gz = gzip_stored(sad);
  CHECK(is_sad(gz));
  CHECK(gunzip(gz) == sad);
  CHECK(flux_from_sad(gz).track(2, 1));
  CHECK_FALSE(is_sad(std::vector<std::uint8_t>{}));
  CHECK_FALSE(is_sad(std::vector<std::uint8_t>(100, 'x')));
}

TEST_CASE("SAM formats: SDF keeps CRC, deleted and missing-data flags", "[sam][floppy]") {
  std::vector<std::uint8_t> sdf(80u * 2u * 6144u);
  auto* track = sdf.data() + (3 * 2 + 1) * 6144;
  track[0] = 3;
  const std::uint8_t data_status[] = {0, 0x08, 0x20};
  std::size_t at = 1;
  for (int i = 0; i < 3; ++i) {
    track[at] = 0;
    track[at + 1] = data_status[i];
    track[at + 2] = 3;
    track[at + 3] = 1;
    track[at + 4] = static_cast<std::uint8_t>(i + 1);
    track[at + 5] = 2;
    at += 8;
    for (int b = 0; b < 512; ++b) {
      track[at + static_cast<std::size_t>(b)] = static_cast<std::uint8_t>(b ^ i);
    }
    at += 512;
  }
  REQUIRE(is_sdf_size(sdf));
  const auto disk = flux_from_sdf(sdf);
  WeakBitRng rng;
  const auto sectors = mfm_format::decode_sectors(*disk.track(3, 1), rng);
  REQUIRE(sectors.size() == 3);
  CHECK(sectors[0].data_crc_ok);
  CHECK_FALSE(sectors[1].data_crc_ok);
  CHECK(sectors[2].deleted);
  CHECK(sectors[0].data[5] == 5);
  CHECK(sectors[2].data[5] == static_cast<std::uint8_t>(5 ^ 2));
  CHECK_THROWS_AS(flux_from_sdf(std::vector<std::uint8_t>(6143)), DiskFormatError);
}

TEST_CASE("SAM formats: SBT is a bootable in-memory MGT disk", "[sam][floppy]") {
  std::vector<std::uint8_t> file(1200);
  for (std::size_t i = 0; i < file.size(); ++i) {
    file[i] = static_cast<std::uint8_t>(i * 7);
  }
  const auto disk = flux_from_sbt(file);
  const auto mgt = mgt_from_flux(disk);
  CHECK(mgt[0] == 19);
  CHECK(std::string(mgt.begin() + 1, mgt.begin() + 11) == "autoExec  ");
  const std::size_t first = 4 * 2 * 10 * 512;
  CHECK(mgt[first] == 19);
  CHECK(mgt[first + 1] == static_cast<std::uint8_t>(1200));
  CHECK(mgt[first + 4] == 0x80);
  CHECK(mgt[first + 510] == 4);
  CHECK(mgt[first + 511] == 2);
  CHECK_THROWS_AS(flux_from_sbt({}), DiskFormatError);
  CHECK_THROWS_AS(flux_from_sbt(std::vector<std::uint8_t>(795592)), DiskFormatError);
  CHECK(is_sam_disk(file, "IMAGE.SBT"));
}

TEST_CASE("SAM formats: SAD rejects out-of-range geometry and sizes", "[sam][floppy]") {
  CHECK_FALSE(is_sad(make_sad(3, 3, 4, 256)));
  CHECK_FALSE(is_sad(make_sad(1, 128, 4, 256)));
  CHECK_FALSE(is_sad(make_sad(1, 3, 256, 256)));
  CHECK_FALSE(is_sad(make_sad(1, 3, 4, 192)));
  CHECK_FALSE(is_sad(make_sad(1, 3, 4, 8192)));
}

TEST_CASE("SAM formats: SDF rejects a sector record past the track end", "[sam][floppy]") {
  std::vector<std::uint8_t> sdf(80u * 2u * 6144u);
  auto* track = sdf.data();
  track[0] = 1;
  track[1] = 0;
  track[2] = 0;
  track[3] = 0;
  track[4] = 0;
  track[5] = 1;
  track[6] = 7;
  track[7] = 0;
  CHECK_THROWS_AS(flux_from_sdf(sdf), DiskFormatError);
}

TEST_CASE("SAM formats: SBT name recognition is case-insensitive and suffix exact", "[sam][floppy]") {
  CHECK(is_sam_disk(std::vector<std::uint8_t>{}, "BOOT.SBT"));
  CHECK(is_sam_disk(std::vector<std::uint8_t>{}, "boot.sbt"));
  CHECK_FALSE(is_sam_disk(std::vector<std::uint8_t>{}, "boot.sbtx"));
  CHECK_FALSE(is_sam_disk(std::vector<std::uint8_t>{}, "sbtx"));
}

} // namespace vitrine::devices

namespace vitrine::devices {
namespace {

void check_sam_read(std::span<const std::uint8_t> image, std::string_view name) {
  try {
    (void)load_sam_disk(image, name);
  } catch (const DiskFormatError&) {
  } catch (const std::bad_alloc&) {
    FAIL("SAM disk damage allocated without limit");
  } catch (const std::length_error&) {
    FAIL("SAM disk damage threw std::length_error");
  } catch (const std::out_of_range&) {
    FAIL("SAM disk damage threw std::out_of_range");
  } catch (const std::runtime_error&) {
    FAIL("SAM disk damage threw a runtime exception other than DiskFormatError");
  } catch (...) {
    FAIL("SAM disk damage threw an unrecognised exception");
  }
}

} // namespace

TEST_CASE("SAM SAD prefixes are refused or give a usable disk", "[sam][floppy][damage]") {
  const auto sad = make_sad(2, 3, 4, 256);
  for (std::size_t length = 0; length <= 300; ++length) {
    CAPTURE(length);
    check_sam_read(std::span<const std::uint8_t>(sad.data(), length), "IMAGE.SAD");
  }
  for (const std::size_t length : {17u, 18u, 21u, 22u}) {
    CAPTURE(length);
    check_sam_read(std::span<const std::uint8_t>(sad.data(), length), "IMAGE.SAD");
  }

  const auto gz = gzip_stored(sad);
  for (std::size_t length = 0; length <= 300; ++length) {
    CAPTURE(length);
    check_sam_read(std::span<const std::uint8_t>(gz.data(), length), "IMAGE.SAD");
  }
}

TEST_CASE("SAM SAD geometry extremes are rejected", "[sam][floppy][damage]") {
  for (const std::uint8_t heads : {std::uint8_t{0}, std::uint8_t{3}, std::uint8_t{0xFF}}) {
    auto image = make_sad(1, 1, 1, 128);
    image[18] = heads;
    CHECK_FALSE(is_sad(image));
    check_sam_read(image, "IMAGE.SAD");
  }
  for (const std::uint8_t cylinders : {std::uint8_t{0}, std::uint8_t{128}, std::uint8_t{0xFF}}) {
    auto image = make_sad(1, 1, 1, 128);
    image[19] = cylinders;
    CHECK_FALSE(is_sad(image));
    check_sam_read(image, "IMAGE.SAD");
  }
  for (const std::uint8_t sectors : {std::uint8_t{0}, std::uint8_t{255}}) {
    auto image = make_sad(1, 1, 1, 128);
    image[20] = sectors;
    CHECK(is_sad(image) == (sectors == 255));
    check_sam_read(image, "IMAGE.SAD");
  }
  for (const std::uint8_t size_code : {std::uint8_t{0}, std::uint8_t{1}, std::uint8_t{0xFF}}) {
    auto image = make_sad(1, 1, 1, 128);
    image[21] = size_code;
    CHECK_FALSE(is_sad(image));
    check_sam_read(image, "IMAGE.SAD");
  }
}

TEST_CASE("SAM SDF track records and data rooms stay contained", "[sam][floppy][damage]") {
  std::vector<std::uint8_t> sdf(80u * 2u * 6144u);
  for (const std::uint8_t record_count : {std::uint8_t{0}, std::uint8_t{255}}) {
    std::memset(sdf.data(), 0, sdf.size());
    sdf[0] = record_count;
    sdf[1] = 0;
    sdf[2] = 0;
    sdf[3] = 0;
    sdf[4] = 0;
    sdf[5] = 0xFF;
    sdf[6] = 0;
    sdf[7] = 0;
    check_sam_read(sdf, "IMAGE.SDF");
  }

  for (std::size_t length = 0; length <= 300; ++length) {
    CAPTURE(length);
    check_sam_read(std::span<const std::uint8_t>(sdf.data(), length), "IMAGE.SDF");
  }
  CHECK_THROWS_AS(flux_from_sdf(std::vector<std::uint8_t>(6143)), DiskFormatError);
}

TEST_CASE("SAM SBT empty and oversized files are refused", "[sam][floppy][damage]") {
  CHECK_THROWS_AS(flux_from_sbt(std::vector<std::uint8_t>{}), DiskFormatError);
  CHECK_THROWS_AS(flux_from_sbt(std::vector<std::uint8_t>(795'592)), DiskFormatError);
  check_sam_read(std::vector<std::uint8_t>{}, "BOOT.SBT");
  check_sam_read(std::vector<std::uint8_t>(795'592), "BOOT.SBT");
  CHECK(is_sam_disk(std::vector<std::uint8_t>{}, "BOOT.SBT"));
}

TEST_CASE("SAM empty, all zero and all FF files are contained", "[sam][floppy][damage]") {
  check_sam_read({}, "IMAGE.SAD");
  for (const std::uint8_t value : {std::uint8_t{0}, std::uint8_t{0xFF}}) {
    std::vector<std::uint8_t> image(983'040, value);
    CHECK_FALSE(is_sad(image));
    check_sam_read(image, "IMAGE.SAD");
  }
  CHECK_FALSE(is_sad(std::vector<std::uint8_t>(300, 0xFF)));
  CHECK_FALSE(is_sad(std::vector<std::uint8_t>{}));
}

} // namespace vitrine::devices

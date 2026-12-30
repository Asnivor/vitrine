// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "common/compress.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/media/mfm_format.h"

#include <catch2/catch_test_macros.hpp>

#include <string_view>

using namespace vitrine::devices;

namespace {

void little(std::vector<std::uint8_t>& out, std::uint32_t value) {
  for (int i = 0; i < 4; ++i) {
    out.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
  }
}

FluxDisk source() {
  std::vector<std::uint8_t> image(2 * 2 * 9 * 512);
  for (std::size_t i = 0; i < image.size(); ++i) {
    image[i] = static_cast<std::uint8_t>(i * 7 + i / 512);
  }
  return flux_from_raw_sectors(image, DiskGeometry{2, 2, 9, 512, 1, 78});
}

// The disk as MAME writes it, half tracks and all if `half`.
std::vector<std::uint8_t> mfi_of(const FluxDisk& disk, bool old, bool half) {
  std::vector<std::uint8_t> out;
  for (const char letter : std::string_view(old ? "MESSFLOPPYIMAGE\0" : "MAMEFLOPPYIMAGE\0", 16)) {
    out.push_back(static_cast<std::uint8_t>(letter));
  }
  little(out, 2 | (half ? 1u << 30 : 0));
  little(out, 2);
  little(out, 0);
  little(out, 0);
  const int steps = half ? 2 : 1;
  std::vector<std::uint8_t> data;
  const std::size_t start = 32 + 16 * static_cast<std::size_t>(2 * steps * 2);
  for (int step = 0; step < 2 * steps; ++step) {
    for (int head = 0; head < 2; ++head) {
      const auto track = step % steps == 0 ? disk.track(step / steps, head) : nullptr;
      if (!track) {
        for (int i = 0; i < 4; ++i) {
          little(out, 0);
        }
        continue;
      }
      std::vector<std::uint8_t> words;
      const int cells = track->cell_count();
      std::uint32_t last = 0;
      std::uint32_t kind = 0;
      const auto at = [&](int cell) { return static_cast<std::uint32_t>(200'000'000LL * cell / cells); };
      for (int cell = 0; cell < cells; ++cell) {
        if (track->cell(cell)) {
          little(words, (old ? kind << 28 : 0) | (at(cell) - last));
          last = at(cell);
          kind ^= 1;
        }
      }
      if (old) {
        little(words, kind << 28 | (200'000'000 - last));
      }
      const auto packed = vitrine::zlib_deflate(words).value();
      little(out, static_cast<std::uint32_t>(start + data.size()));
      little(out, static_cast<std::uint32_t>(packed.size()));
      little(out, static_cast<std::uint32_t>(words.size()));
      little(out, 0);
      data.insert(data.end(), packed.begin(), packed.end());
    }
  }
  out.insert(out.end(), data.begin(), data.end());
  return out;
}

} // namespace

TEST_CASE("MFI: both versions give the disk back", "[mfi]") {
  const FluxDisk disk = source();
  for (const bool old : {false, true}) {
    for (const bool half : {false, true}) {
      CAPTURE(old, half);
      const auto image = mfi_of(disk, old, half);
      REQUIRE(is_mfi(image));
      const FluxDisk read = load_disk_image(image);
      WeakBitRng rng;
      for (int cylinder = 0; cylinder < 2; ++cylinder) {
        for (int head = 0; head < 2; ++head) {
          const auto track = read.track(cylinder, head);
          REQUIRE(track);
          CHECK(track->cell_count() == disk.track(cylinder, head)->cell_count());
          const auto sectors = mfm_format::decode_sector_locations(*track, rng);
          const auto wanted = mfm_format::decode_sector_locations(*disk.track(cylinder, head), rng);
          REQUIRE(sectors.size() == 9);
          for (std::size_t i = 0; i < 9; ++i) {
            CHECK(sectors[i].sector.data_crc_ok);
            CHECK(sectors[i].sector.data == wanted[i].sector.data);
          }
        }
      }
    }
  }
}

TEST_CASE("MFI: a damaged image is refused", "[mfi][damage]") {
  CHECK_FALSE(is_mfi(std::vector<std::uint8_t>{'M', 'A', 'M', 'E'}));
  auto image = mfi_of(source(), false, false);
  for (const std::size_t length : {std::size_t{32}, std::size_t{60}, std::size_t{96}, image.size() - 1}) {
    CHECK_THROWS_AS(flux_from_mfi(std::span(image).first(length)), DiskFormatError);
  }
  auto many = image;
  many[17] = 1; // 258 cylinders
  CHECK_THROWS_AS(flux_from_mfi(many), DiskFormatError);
  auto large = image;
  large[32 + 11] = 0x7F; // a track of 2 GB
  CHECK_THROWS_AS(flux_from_mfi(large), DiskFormatError);
  auto spoilt = image;
  spoilt[32 + 64] ^= 0xFF; // the first track's compressed bytes
  CHECK_THROWS_AS(flux_from_mfi(spoilt), DiskFormatError);
}

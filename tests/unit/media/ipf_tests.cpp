// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/atarist/st.h"
#include "devices/storage/floppy/media/amiga_format.h"
#include "devices/storage/floppy/media/gcr_disk.h"
#include "media/convert/convert.h"
#include "media/create/blank.h"
#include "media/look/disk_map.h"
#include "media/medium/medium.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <span>
#include <string_view>
#include <vector>

// The media tool's reading of IPF images: every kind of disk one can hold, and not only the PC's kind of track.

namespace vitrine {
namespace {

using Bytes = std::vector<std::uint8_t>;

void put32(Bytes& out, std::size_t value) {
  for (const int shift : {24, 16, 8, 0}) {
    out.push_back(static_cast<std::uint8_t>(value >> shift));
  }
}

void record(Bytes& out, std::string_view type, const Bytes& contents) {
  out.insert(out.end(), type.begin(), type.end());
  put32(out, 12 + contents.size());
  put32(out, 0); // its check, which isn't read
  out.insert(out.end(), contents.begin(), contents.end());
}

// An IPF whose every track is one block of cells as they are.
Bytes ipf_of(int cylinders, int sides, const std::function<Bytes(int, int, int&)>& cells_of) {
  Bytes out;
  record(out, "CAPS", {});
  record(out, "INFO", Bytes(84));
  Bytes data;
  int key = 0;
  for (int c = 0; c < cylinders; ++c) {
    for (int s = 0; s < sides; ++s) {
      int count = 0;
      const auto cells = cells_of(c, s, count); // the first in the top bit
      ++key;
      Bytes image;
      for (const int x : {c, s, 2, 1, (count + 7) / 8, 0, 0, count, 0, count, 1, 0, 0, key, 0, 0, 0}) {
        put32(image, static_cast<std::size_t>(x));
      }
      record(out, "IMGE", image);
      Bytes block;
      for (const int x : {count, 0, 0, 0, 2, 4, 0, 32}) { // raw cells, sizes in bits, the elements after this
        put32(block, static_cast<std::size_t>(x));
      }
      block.push_back(3 << 5 | 2); // data, its size in three bytes
      for (const int shift : {16, 8, 0}) {
        block.push_back(static_cast<std::uint8_t>(count >> shift));
      }
      block.insert(block.end(), cells.begin(), cells.end());
      block.push_back(0);
      Bytes head;
      put32(head, block.size());
      put32(head, block.size() * 8);
      put32(head, 0);
      put32(head, static_cast<std::size_t>(key));
      record(data, "DATA", head);
      data.insert(data.end(), block.begin(), block.end());
    }
  }
  out.insert(out.end(), data.begin(), data.end());
  return out;
}

Bytes ipf_of(const devices::FluxDisk& disk) {
  return ipf_of(disk.cylinders(), disk.sides(), [&](int c, int s, int& count) {
    const auto track = disk.track(c, s);
    count = track->cell_count();
    Bytes cells(static_cast<std::size_t>(count + 7) / 8);
    for (int i = 0; i < count; ++i) {
      cells[static_cast<std::size_t>(i / 8)] |= static_cast<std::uint8_t>((track->cell(i) ? 0x80 : 0) >> (i % 8));
    }
    return cells;
  });
}

} // namespace

TEST_CASE("Amiga tracks: what is built reads back", "[amiga][floppy][media]") {
  Bytes data(11 * 512);
  for (std::size_t i = 0; i < data.size(); ++i) {
    data[i] = static_cast<std::uint8_t>(i * 7 + i / 512);
  }
  const auto track = devices::amiga_format::build_track(40, 1, data);
  const auto found = devices::amiga_format::decode_sector_locations(*track);
  REQUIRE(found.size() == 11);
  for (std::size_t n = 0; n < found.size(); ++n) {
    const auto& s = found[n].sector;
    CHECK(s.c == 40);
    CHECK(s.h == 1);
    CHECK(s.r == n);
    CHECK(s.id_crc_ok);
    CHECK(s.data_crc_ok);
    CHECK(std::ranges::equal(s.data, std::span(data).subspan(n * 512, 512)));
  }
}

TEST_CASE("Media: an Amiga's IPF shows its files and tracks, and becomes an ADF", "[media][disk][ipf]") {
  const auto adf = media::make_blank(*media::find_blank("amiga"), {});
  const auto m = media::open_medium(ipf_of(devices::amiga_format::disk_from_adf(adf)), "disk.ipf");
  CHECK(m.format()->id == "ipf");
  CHECK(m.problem.empty());
  REQUIRE(m.volumes.size() == 1);
  REQUIRE(m.volumes[0].files != nullptr);
  CHECK(m.volumes[0].files->name().starts_with("AmigaDOS"));
  const auto map = media::disk_map(m);
  CHECK(map.recorded);
  CHECK(map.tracks.size() == 160);
  CHECK(map.sectors == 1760);
  CHECK(map.bad == 0);
  const auto back = media::convert(m, *media::find_target("adf"));
  CHECK(back.image == adf);
  CHECK(back.losses.empty());
  // a format that has no place for them says so
  CHECK_FALSE(media::convert(m, *media::find_target("edsk")).losses.empty());
  // and an ADF's own tracks go into an HFE whole
  const auto hfe = media::convert(media::open_medium(adf, "disk.adf"), *media::find_target("hfe"));
  CHECK(hfe.losses.empty());
  const auto read = media::open_medium(hfe.image, "disk.hfe");
  REQUIRE(read.volumes.size() == 1);
  CHECK(read.volumes[0].files != nullptr);
}

TEST_CASE("Media: a Commodore's IPF gives its sectors", "[media][disk][ipf]") {
  const auto disk = devices::load_d64(media::make_blank(*media::find_blank("c64"), {}));
  const auto ipf = ipf_of(35, 1, [&](int c, int, int& count) {
    const auto& track = disk.tracks[static_cast<std::size_t>(c) * 2];
    count = static_cast<int>(track.bit_count);
    return track.bits;
  });
  const auto m = media::open_medium(ipf, "disk.ipf");
  CHECK(m.problem.empty());
  REQUIRE(m.volumes.size() == 1);
  REQUIRE(m.volumes[0].files != nullptr);
  CHECK(m.volumes[0].files->name().starts_with("Commodore"));
  const auto map = media::disk_map(m);
  CHECK(map.sectors == 683);
  CHECK(map.bad == 0);
}

TEST_CASE("Media: an Atari ST's IPF shows its files", "[media][disk][ipf]") {
  const auto disk = devices::load_st(media::make_blank(*media::find_blank("st"), {})).disk;
  const auto m = media::open_medium(ipf_of(disk), "disk.ipf");
  REQUIRE(m.volumes.size() == 1);
  REQUIRE(m.volumes[0].files != nullptr);
  CHECK(m.volumes[0].files->name().starts_with("FAT12"));
  CHECK(media::disk_map(m).bad == 0);
}

TEST_CASE("Media: a disk with no sectors that can be read still shows its tracks", "[media][disk][ipf]") {
  const auto m = media::open_medium(ipf_of(80, 2,
                                           [](int c, int s, int& count) {
                                             count = 100'000;
                                             Bytes cells(12'500);
                                             for (std::size_t i = 0; i < cells.size(); ++i) {
                                               cells[i] = (i + static_cast<std::size_t>(c * 2 + s)) % 5 == 0 ? 0x92 : 0xAA;
                                             }
                                             return cells;
                                           }),
                                    "disk.ipf");
  CHECK_FALSE(m.problem.empty());
  const auto map = media::disk_map(m);
  CHECK(map.tracks.size() == 160);
  CHECK(map.sectors == 0);
}

TEST_CASE("Media: real IPFs of every machine we have show their sectors (local)", "[media][disk][ipf][local]") {
  const auto root = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";
  int disks = 0;
  for (const auto* folder : {"ipf", "amiga/ipf"}) {
    if (!std::filesystem::is_directory(root / folder)) {
      continue;
    }
    for (const auto& f : std::filesystem::directory_iterator(root / folder)) {
      if (f.path().extension() != ".ipf") {
        continue;
      }
      INFO(f.path().filename().string());
      const auto m = media::open_medium_file(f.path());
      const auto map = media::disk_map(m);
      CHECK(map.tracks.size() >= 18); // a Spectrum game may use no more
      CHECK(map.sectors > 0);
      ++disks;
    }
  }
  if (disks == 0) {
    SKIP("no local IPF images");
  }
}

} // namespace vitrine

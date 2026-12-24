// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// A closer look at media: the tracks of disks, searching, and comparing.

#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/media/mfm_format.h"
#include "media/convert/convert.h"
#include "media/create/blank.h"
#include "media/edit/edit.h"
#include "media/look/byte_search.h"
#include "media/look/compare.h"
#include "media/look/disk_map.h"
#include "media/look/disk_picture.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <string>
#include <vector>

using namespace vitrine::media;
namespace devices = vitrine::devices;

namespace {

using Bytes = std::vector<std::uint8_t>;

Medium blank(const char* kind) {
  const auto* b = find_blank(kind);
  REQUIRE(b != nullptr);
  return open_medium(make_blank(*b, {}), "disk." + std::string(b->extension));
}

Bytes text(std::string_view s) { return {s.begin(), s.end()}; }

} // namespace

TEST_CASE("Disk map: a recorded disk's sectors, with what is wrong with each", "[media][look]") {
  devices::FluxDisk disk;
  for (int c = 0; c < 40; ++c) {
    std::vector<devices::TrackSector> sectors;
    for (int n = 0; n < 9; ++n) {
      devices::TrackSector s;
      s.c = static_cast<std::uint8_t>(c);
      s.r = static_cast<std::uint8_t>(n + 1);
      s.n = 2;
      s.data = Bytes(512, static_cast<std::uint8_t>(n));
      if (c == 5) {
        s.deleted = n == 1;
        s.data_crc_error = n == 2;
        s.no_data = n == 4;
        if (n == 6) {
          s.weak_copies = {Bytes(512, 0x55), Bytes(512, 0xAA)};
        }
      }
      sectors.push_back(std::move(s));
    }
    disk.set_track(c, 0, devices::mfm_format::build_standard_track(sectors, 54));
  }
  disk.declare_geometry(40, 1);
  const auto medium = open_medium(devices::edsk_from_flux(disk), "disk.dsk");
  const auto map = disk_map(medium);
  CHECK(map.recorded);
  CHECK(map.cylinders == 40);
  REQUIRE(map.tracks.size() == 40);
  CHECK(map.sectors == 360);
  CHECK(map.deleted == 1);
  CHECK(map.weak == 1);
  CHECK(map.missing == 1);
  CHECK(map.bad >= 1);
  const auto& t = map.tracks[5];
  CHECK(t.encoding == "MFM");
  REQUIRE(t.sectors.size() == 9);
  CHECK(t.sectors[1].deleted);
  CHECK_FALSE(t.sectors[2].data_ok);
  CHECK_FALSE(t.sectors[4].has_data);
  CHECK(t.sectors[6].weak);
  CHECK(t.sectors[0].good());
  CHECK(t.unusual); // the sector without data
  CHECK_FALSE(map.tracks[4].unusual);
  // the same drawn round: track 0 outermost, its start at the top, and a place on it leads back to the sector
  CHECK_FALSE(t.surface.empty());
  const auto drawn = disk_picture(map, 0, 200);
  CHECK(drawn.width == 200);
  REQUIRE(drawn.rgba.size() == 200u * 200u);
  CHECK(drawn.rgba[0] == 0);                              // nothing outside it
  CHECK(drawn.rgba[100 * 200 + 100] == 0);                // nor in the hole
  CHECK(drawn.rgba[100 * 200 + 190] >> 24 == 0xFF);
  const auto outer = disk_place(map, 0, 0.5 + 0.47, 0.5); // a quarter round
  CHECK(outer.track == 0);
  CHECK(outer.sector >= 1);
  CHECK(outer.sector <= 3);
  CHECK(disk_place(map, 0, 0.5, 0.5).track == -1);
  // where they are: one after another, with the gap between them
  const auto& u = map.tracks[4];
  for (std::size_t i = 1; i < u.sectors.size(); ++i) {
    CHECK(u.sectors[i].start > u.sectors[i - 1].start + u.sectors[i - 1].length);
  }
  CHECK(u.sectors[0].gap >= 78); // the EDSK's own gap 3, and the sync after it
  CHECK(u.sectors[0].gap <= 78 + 16);
  REQUIRE(u.sectors[3].at);
  CHECK(medium.sectors->bytes(*u.sectors[3].at, 512) == Bytes(512, 3));
}

TEST_CASE("Disk map: a Commodore's zones, plain and as a recording", "[media][look]") {
  const auto d64 = blank("c64");
  const auto plain = disk_map(d64);
  CHECK_FALSE(plain.recorded);
  CHECK(plain.sectors == 683);
  REQUIRE(plain.tracks.size() == 35);
  CHECK(plain.tracks[17].sectors.size() == 19);
  const auto g64 = open_medium(convert(d64, *find_target("g64")).image, "disk.g64");
  const auto recorded = disk_map(g64);
  CHECK(recorded.recorded);
  CHECK(recorded.sectors == 683);
  CHECK(recorded.bad == 0);
  CHECK(std::ranges::none_of(recorded.tracks, &MapTrack::unusual));
  const auto& bam = *std::ranges::find(recorded.tracks[17].sectors, 0, &MapSector::number);
  REQUIRE(bam.at);
  CHECK(*bam.at == 357 * 256);
  CHECK(bam.length > 0.03);
  CHECK(bam.length < 0.06);
}

TEST_CASE("Disk map: plain images are divided as their machine does it", "[media][look]") {
  const struct {
    const char* kind;
    int cylinders, sides;
    std::size_t sectors;
    int bytes;
  } kDisks[] = {{"amiga", 80, 2, 11, 512}, {"pc-1440", 80, 2, 18, 512}, {"pc-360", 40, 2, 9, 512},
                {"st", 80, 2, 9, 512},     {"trdos", 80, 2, 16, 256},   {"bbc", 80, 1, 10, 256},
                {"plusd", 80, 2, 10, 512}, {"1581", 80, 2, 10, 512},    {"apple2", 35, 1, 16, 256}};
  for (const auto& d : kDisks) {
    INFO(d.kind);
    const auto medium = blank(d.kind);
    const auto map = disk_map(medium);
    CHECK(map.cylinders == d.cylinders);
    CHECK(map.sides == d.sides);
    CHECK(map.tracks.at(0).sectors.size() == d.sectors);
    CHECK(map.tracks[0].sectors[0].bytes == d.bytes);
    CHECK(map.bad == 0);
  }
  CHECK_THROWS(disk_map(blank("tap")));
}

TEST_CASE("Search: text in any case and in the machines' own characters, and bytes with gaps", "[media][look]") {
  auto bytes = Bytes(64, 0);
  const auto put = [&](std::size_t at, const Bytes& what) {
    std::ranges::copy(what, bytes.begin() + static_cast<std::ptrdiff_t>(at));
  };
  put(3, text("Hello"));
  put(20, {8, 5, 12, 12, 15});             // a Commodore's screen
  put(40, {0xC8, 0xC5, 0xCC, 0xCC, 0xCF}); // an Apple's
  put(50, {45, 42, 49, 49, 52});           // a ZX81's
  const MemorySource source(bytes);
  const SearchPattern hello("hello");
  std::vector<std::uint64_t> places;
  for (std::uint64_t from = 0;;) {
    const auto hit = find_bytes(source, hello, from);
    if (!hit) {
      break;
    }
    places.push_back(hit->at);
    from = hit->at + 1;
  }
  CHECK(places == std::vector<std::uint64_t>{3, 20, 40, 50});
  CHECK(find_bytes(source, hello, 20)->characters == "Commodore screen codes");
  CHECK(find_bytes(source, hello, 40, true)->at == 20);
  CHECK_FALSE(find_bytes(source, hello, 3, true));
  CHECK(find_bytes(source, SearchPattern("48 ?? 6C"), 0)->at == 3);
  CHECK(find_bytes(source, SearchPattern("&6F"), 0)->at == 7);
  CHECK_FALSE(find_bytes(source, SearchPattern("\"48 65\""), 0)); // in quotes it is text
  CHECK_THROWS(SearchPattern(""));
  CHECK_THROWS(SearchPattern("?? ??"));
  // across the pieces it is read in
  Bytes large((1u << 20) + 10, 0);
  std::ranges::copy(text("edge"), large.begin() + (1u << 20) - 2);
  CHECK(find_bytes(MemorySource(large), SearchPattern("edge"), 0)->at == (1u << 20) - 2);
  CHECK(find_bytes(MemorySource(large), SearchPattern("edge"), large.size(), true)->at == (1u << 20) - 2);
  CHECK(parse_bytes("A9 00") == Bytes{0xA9, 0});
  CHECK(parse_bytes("FACADE") == text("FACADE"));
  CHECK(parse_bytes("&FACADE") == Bytes{0xFA, 0xCA, 0xDE});
  CHECK_THROWS(parse_bytes("A9 ??"));
}

TEST_CASE("Search and compare: the files of two disks", "[media][look]") {
  ImageEdit a(blank("pc-720")), b(blank("st"));
  (void)a.add(0, "", {"SAME.TXT", text("the same"), {}, {}});
  (void)b.add(0, "", {"SAME.TXT", text("the same"), {}, {}});
  (void)a.add(0, "", {"GAME.DAT", text("lives: 3 to go"), {}, {}});
  (void)b.add(0, "", {"GAME.DAT", text("lives: 9 to go"), {}, {}});
  (void)a.make_folder(0, "", "SUB");
  (void)a.add(0, "SUB", {"ONLY.TXT", text("lives here"), {}, {}});
  (void)b.add(0, "", {"NEW.TXT", text("x"), {}, {}});
  const auto hits = find_in_files(a.medium(), SearchPattern("LIVES"), 10);
  REQUIRE(hits.size() == 2);
  CHECK(std::ranges::any_of(hits, [](const auto& h) { return h.path == "SUB/ONLY.TXT" && h.hit.at == 0; }));
  const auto all = compare_files(*a.medium().volumes[0].files, *b.medium().volumes[0].files);
  using Result = FileCompared::Result;
  const auto result = [&](std::string_view path) {
    const auto it = std::ranges::find(all, path, &FileCompared::path);
    REQUIRE(it != all.end());
    return it->result;
  };
  CHECK(all.size() == 5);
  CHECK(result("SAME.TXT") == Result::Same);
  CHECK(result("GAME.DAT") == Result::Different);
  CHECK(result("SUB") == Result::FirstOnly);
  CHECK(result("SUB/ONLY.TXT") == Result::FirstOnly);
  CHECK(result("NEW.TXT") == Result::SecondOnly);
  CHECK(all.back().path == "SAME.TXT"); // what differs comes first
  const auto d = compare_bytes(MemorySource(text("lives: 3 to go")), MemorySource(text("lives: 9 to go!")));
  CHECK(d.different == 1);
  REQUIRE(d.ranges.size() == 1);
  CHECK(d.ranges[0].offset == 7);
  CHECK_FALSE(d.same());
}

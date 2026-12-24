// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The BBC Micro's DFS discs (formats/acorn): an .ssd assembled here becomes an FM disc whose catalogue
// reads back (analysis): the title, each file as *INFO shows it (BASIC by its exec address, else its
// load and exec addresses with the I/O processor's FF), the locked flag, and the free space. An FSD dump
// keeps its sectors' IDs, deleted data, CRC errors, weak bits and unformatted tracks.

#include "devices/storage/floppy/analysis/disk_info.h"
#include "devices/storage/floppy/formats/acorn/acorn_formats.h"
#include "devices/storage/floppy/media/fm_format.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <string>
#include <vector>

using namespace vitrine::devices;

namespace {

struct DfsFile {
  std::string name;  // up to seven characters, in $
  bool locked;
  int load, exec, length, start;  // 18-bit addresses: the top two bits set are the I/O processor
};

// An 80-track .ssd (10 sectors of 256 a track) with these files in its catalogue.
std::vector<std::uint8_t> make_ssd(const std::vector<DfsFile>& files) {
  std::vector<std::uint8_t> d(80 * 10 * 256, 0xE5);
  std::fill(d.begin(), d.begin() + 512, 0);
  const std::string title = "TESTDISC1234";
  std::copy_n(title.begin(), 8, d.begin());
  std::copy_n(title.begin() + 8, 4, d.begin() + 256);
  d[256 + 5] = static_cast<std::uint8_t>(files.size() * 8);
  d[256 + 6] = 0x30 | ((800 >> 8) & 3);  // boot option 3, the sector count's top bits
  d[256 + 7] = 800 & 0xFF;
  for (std::size_t i = 0; i < files.size(); ++i) {
    const auto& f = files[i];
    auto* n = d.data() + 8 + i * 8;
    std::fill(n, n + 7, ' ');
    std::copy(f.name.begin(), f.name.end(), n);
    n[7] = static_cast<std::uint8_t>('$' | (f.locked ? 0x80 : 0));
    auto* m = d.data() + 256 + 8 + i * 8;
    m[0] = static_cast<std::uint8_t>(f.load);
    m[1] = static_cast<std::uint8_t>(f.load >> 8);
    m[2] = static_cast<std::uint8_t>(f.exec);
    m[3] = static_cast<std::uint8_t>(f.exec >> 8);
    m[4] = static_cast<std::uint8_t>(f.length);
    m[5] = static_cast<std::uint8_t>(f.length >> 8);
    m[6] = static_cast<std::uint8_t>(((f.exec >> 16) & 3) << 6 | ((f.length >> 16) & 3) << 4 |
                                     ((f.load >> 16) & 3) << 2 | ((f.start >> 8) & 3));
    m[7] = static_cast<std::uint8_t>(f.start);
  }
  return d;
}

} // namespace

TEST_CASE("Acorn DFS: an .ssd's catalogue, its files as *INFO shows them", "[floppy][acorn]") {
  const auto ssd = make_ssd({{"PROG", false, 0x31900, 0x38023, 0x0F00, 2},
                             {"CODE", true, 0x01100, 0x029AB, 0x2700, 18},
                             {"!BOOT", false, 0x3FFFF, 0x3FFFF, 0x0010, 57}});
  REQUIRE(is_acorn_disc_name("Test.SSD"));
  const auto disk = load_acorn_disc("Test.SSD", ssd);
  const auto report = analyse_disk(disk);
  CHECK(report.cylinders == 80);
  CHECK(report.filesystem == "Acorn DFS");
  CHECK(report.label == "TESTDISC1234");
  REQUIRE(report.files.size() == 3);
  CHECK(report.files[0].name == "$.PROG");
  CHECK(report.files[0].kind == "BASIC");
  CHECK(report.files[0].length == 0x0F00);
  CHECK_FALSE(report.files[0].read_only);
  CHECK(report.files[1].name == "$.CODE");
  CHECK(report.files[1].kind == "load 001100 exec 0029AB");
  CHECK(report.files[1].read_only);
  CHECK(report.files[2].name == "$.!BOOT");
  CHECK(report.files[2].kind == "load FFFFFF exec FFFFFF");
  // 800 sectors, the catalogue's two and the files' 15 + 39 + 1 used
  CHECK(report.free_bytes == (800 - 2 - 15 - 39 - 1) * 256);
}

namespace {

struct FsdSector {
  std::uint8_t c, h, r, n;
  std::uint8_t size_code, error;  // the size read (128 << code) and the 8271's result
  std::uint8_t fill;
};

void fsd_track(std::vector<std::uint8_t>& d, int track, const std::vector<FsdSector>& sectors, bool readable = true) {
  d.push_back(static_cast<std::uint8_t>(track));
  d.push_back(static_cast<std::uint8_t>(sectors.size()));
  if (sectors.empty()) {
    return;
  }
  d.push_back(readable ? 0xFF : 0x00);
  for (const auto& s : sectors) {
    d.insert(d.end(), {s.c, s.h, s.r, s.n});
    if (readable) {
      d.push_back(s.size_code);
      d.push_back(s.error);
      d.insert(d.end(), static_cast<std::size_t>(128 << s.size_code), s.fill);
    }
  }
}

} // namespace

TEST_CASE("Acorn FSD: sector IDs, deleted data, CRC errors, weak bits, unformatted tracks", "[floppy][acorn]") {
  std::vector<std::uint8_t> d = {'F', 'S', 'D', 1, 2, 3, 4, 5};
  for (const char c : std::string("A Protected Disc")) {
    d.push_back(static_cast<std::uint8_t>(c));
  }
  d.push_back(0);
  d.push_back(4);  // tracks 0-4
  std::vector<FsdSector> t0;
  for (std::uint8_t r = 0; r < 10; ++r) {
    t0.push_back({0, 0, r, 1, 1, 0x00, static_cast<std::uint8_t>(r)});
  }
  fsd_track(d, 0, t0);
  // track 1: an ID claiming track 9, deleted data, a CRC error
  fsd_track(d, 1, {{9, 0, 0, 1, 1, 0x00, 0x11}, {1, 0, 1, 1, 1, 0x20, 0x22}, {1, 0, 2, 1, 1, 0x0E, 0x33}});
  fsd_track(d, 2, {});  // unformatted
  fsd_track(d, 3, {{3, 0, 0, 1, 0, 0, 0}, {3, 0, 1, 1, 0, 0, 0}}, false);  // unreadable: format bytes
  // track 4: a lone sector with a CRC error, its ID track 0 sector 2: the known weak-bit protection
  fsd_track(d, 4, {{0, 0, 2, 1, 1, 0x0E, 0x44}});

  REQUIRE(is_acorn_disc_name("game.FSD"));
  const auto disk = load_acorn_disc("game.FSD", d);
  CHECK(disk.cylinders() == 5);
  WeakBitRng rng(1);
  const auto track = [&](int c) { return fm_format::decode_sectors(*disk.track(c, 0), rng); };

  const auto s0 = track(0);
  REQUIRE(s0.size() == 10);
  CHECK(s0[3].r == 3);
  CHECK(s0[3].data_crc_ok);
  CHECK(s0[3].data[100] == 3);

  const auto s1 = track(1);
  REQUIRE(s1.size() == 3);
  CHECK(s1[0].c == 9);
  CHECK((s1[0].data_crc_ok && !s1[0].deleted));
  CHECK((s1[1].deleted && s1[1].data_crc_ok && s1[1].data[0] == 0x22));
  CHECK((!s1[2].data_crc_ok && s1[2].data[0] == 0x33));

  CHECK(track(2).empty());  // no IDs at all

  const auto s3 = track(3);
  REQUIRE(s3.size() == 2);
  CHECK(s3[0].data[0] == 0xE5);

  // the weak sector: its first 24 bytes as dumped, then different on each read
  const auto a = track(4), b = track(4);
  REQUIRE(a.size() == 1);
  CHECK(a[0].data[10] == 0x44);
  CHECK_FALSE(a[0].data_crc_ok);
  CHECK(std::vector<std::uint8_t>(a[0].data.begin() + 24, a[0].data.end()) !=
        std::vector<std::uint8_t>(b[0].data.begin() + 24, b[0].data.end()));
}

TEST_CASE("Acorn DFS: an .ssd of two sides has one after the other, and goes back as a .dsd", "[floppy][acorn]") {
  constexpr std::size_t kTrack = 10 * 256, kSide = 80 * kTrack;
  std::vector<std::uint8_t> ssd(2 * kSide);
  for (std::size_t i = 0; i < ssd.size(); ++i) {
    ssd[i] = static_cast<std::uint8_t>(i / kTrack + (i % 251));
  }
  const auto disk = load_acorn_disc("torch.ssd", ssd);
  CHECK(disk.sides() == 2);
  const auto dsd = acorn_disc_from_flux(disk, "torch.dsd");
  REQUIRE(dsd.size() == ssd.size());
  const auto same = [&](std::size_t in_dsd, std::size_t in_ssd) {
    return std::equal(dsd.begin() + static_cast<std::ptrdiff_t>(in_dsd * kTrack),
                      dsd.begin() + static_cast<std::ptrdiff_t>((in_dsd + 1) * kTrack),
                      ssd.begin() + static_cast<std::ptrdiff_t>(in_ssd * kTrack));
  };
  CHECK(same(0, 0));     // track 0, the first side
  CHECK(same(1, 80));    // and the second
  CHECK(same(158, 79));  // track 79
  CHECK(same(159, 159));
}

TEST_CASE("Torch CPN: the directory in a disc's first sectors, and its programs", "[floppy][acorn]") {
  std::vector<std::uint8_t> disc(0x800, 0xE5);
  const auto entry = [&](std::size_t i, std::uint8_t start, const std::string& name) {
    const std::uint8_t head[] = {start, static_cast<std::uint8_t>(start == 0xFF ? 0xFF : 0), 5, 0, 0};
    std::copy(std::begin(head), std::end(head), disc.begin() + static_cast<std::ptrdiff_t>(i * 16));
    std::copy(name.begin(), name.end(), disc.begin() + static_cast<std::ptrdiff_t>(i * 16 + 5));
  };
  entry(0, 0x20, "READ    ME ");
  entry(1, 0x30, "ADV     COM");
  entry(2, 0xFF, "OLD     COM");
  CHECK(is_torch_cpn_disc(disc));
  CHECK(torch_cpn_programs(disc) == std::vector<std::string>{"ADV"});
  CHECK_FALSE(is_torch_cpn_disc(make_ssd({{"PROG", false, 0x31900, 0x38023, 0x0F00, 2}}))); // a DFS catalogue
  CHECK_FALSE(is_torch_cpn_disc({}));
}

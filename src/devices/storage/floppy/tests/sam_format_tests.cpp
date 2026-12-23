// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// SAM Coupé disk images (formats/sam): SAD (plain and gzipped) and SDF become flux disks whose
// sectors read back as written, with SDF's CRC errors, deleted data and missing data fields kept;
// and a TOSEC SAD (local) reads as a SAM disk. SBT files go onto an MGT disk as a bootable file.
// Teledisk (formats/td0): each storage method, and TOSEC's SAM TD0s (local; plain and compressed). The
// MGT directory (analysis): SAMDOS and G+DOS catalogues.

#include "devices/storage/floppy/analysis/disk_info.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/sam/sam_formats.h"
#include "devices/storage/floppy/media/fm_format.h"
#include "devices/storage/floppy/media/mfm_format.h"

#include "common/compress.h"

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
  REQUIRE(vitrine::gunzip(gz) == sad);
  REQUIRE(is_sad(gz));
  check_sad(flux_from_sad(gz), 1, 4, 18, 256);
  CHECK_FALSE(is_sad(std::vector<std::uint8_t>(100, 0x41)));
  CHECK_FALSE(vitrine::gunzip(sad));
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

namespace {

std::uint16_t td0_crc(const std::vector<std::uint8_t>& d, std::size_t n) {
  std::uint16_t crc = 0;
  for (std::size_t i = 0; i < n; ++i) {
    crc = static_cast<std::uint16_t>(crc ^ (d[i] << 8));
    for (int b = 0; b < 8; ++b) {
      crc = static_cast<std::uint16_t>((crc & 0x8000) != 0 ? (crc << 1) ^ 0xA097 : crc << 1);
    }
  }
  return crc;
}

std::vector<std::uint8_t> read_local(const std::filesystem::path& p) {
  std::ifstream in(p, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

} // namespace

TEST_CASE("TD0: a plain Teledisk image's sectors unpack by each storage method", "[floppy][td0]") {
  // header: "TD", volume 0, check, version 2.1, 250K, 3.5" DD, no comment, DOS 0, 2 sides, CRC
  std::vector<std::uint8_t> d = {'T', 'D', 0, 0, 0x15, 0, 3, 0, 0, 2, 0, 0};
  const auto crc = td0_crc(d, 10);
  d[10] = static_cast<std::uint8_t>(crc);
  d[11] = static_cast<std::uint8_t>(crc >> 8);
  // track 0 side 1: four 512-byte sectors (the track header's CRC 0 is not checked)
  for (const int b : {4, 0, 1, 0}) {
    d.push_back(static_cast<std::uint8_t>(b));
  }
  const auto sector = [&](int r, int flags) {
    for (const int b : {0, 1, r, 2, flags, 0}) {
      d.push_back(static_cast<std::uint8_t>(b));
    }
  };
  // 1: raw
  sector(1, 0);
  d.push_back(static_cast<std::uint8_t>(513 & 0xFF));
  d.push_back(static_cast<std::uint8_t>(513 >> 8));
  d.push_back(0);
  for (int i = 0; i < 512; ++i) {
    d.push_back(static_cast<std::uint8_t>(i * 3));
  }
  // 2: "AB" 256 times
  sector(2, 0);
  for (const int b : {5, 0, 1, 0x00, 0x01, 0x41, 0x42}) {  // count 256, "AB"
    d.push_back(static_cast<std::uint8_t>(b));
  }
  // 3: runs: 4 literal bytes, then a 4-byte fragment (2^2) 127 times
  sector(3, 0x04);  // deleted data
  const std::vector<int> runs = {0, 4, 1, 2, 3, 4, 2, 127, 9, 8, 7, 6};
  d.push_back(static_cast<std::uint8_t>(runs.size() + 1));
  d.push_back(0);
  d.push_back(2);
  for (const int b : runs) {
    d.push_back(static_cast<std::uint8_t>(b));
  }
  // 4: not allocated: no data kept, read as DOS filler
  sector(4, 0x10);
  d.push_back(0xFF);  // the end

  REQUIRE(is_td0(d));
  const auto disk = load_disk_image(d);
  WeakBitRng rng;
  const auto found = mfm_format::decode_sectors(*disk.track(0, 1), rng);
  REQUIRE(found.size() == 4);
  for (const auto& s : found) {
    CHECK(s.data_crc_ok);
    REQUIRE(s.data.size() == 512);
  }
  CHECK(found[0].data[100] == static_cast<std::uint8_t>(300));
  CHECK(found[1].data[0] == 'A');
  CHECK(found[1].data[511] == 'B');
  CHECK(found[2].deleted);
  CHECK(found[2].data[0] == 1);
  CHECK(found[2].data[4] == 9);
  CHECK(found[2].data[511] == 6);
  CHECK(found[3].data[0] == 0xE5);
  d[10] ^= 1;
  CHECK_FALSE(is_td0(d));  // a damaged header
}

TEST_CASE("TD0: a single-density track is laid out in FM", "[floppy][td0]") {
  std::vector<std::uint8_t> image = {'T', 'D', 0, 0, 0x15, 0, 1, 0, 0, 1, 0, 0};
  const auto crc = td0_crc(image, 10);
  image[10] = static_cast<std::uint8_t>(crc);
  image[11] = static_cast<std::uint8_t>(crc >> 8);
  constexpr std::uint8_t kFmHead0 = 0x80;
  // One track of one 128-byte sector, all A5h.
  image.insert(image.end(), {1, 0, kFmHead0, 0, 0, 0, 1, 0, 0, 0});
  image.insert(image.end(), {5, 0, 1, 64, 0, 0xA5, 0xA5, 0xFF});
  const auto disk = load_disk_image(image);
  WeakBitRng rng;
  CHECK(mfm_format::decode_sectors(*disk.track(0, 0), rng).empty());
  const auto found = fm_format::decode_sectors(*disk.track(0, 0), rng);
  REQUIRE(found.size() == 1);
  CHECK(found[0].data_crc_ok);
  CHECK(found[0].data == std::vector<std::uint8_t>(128, 0xA5));
}

TEST_CASE("TD0: TOSEC's SAM Teledisk images read as SAM disks (local)", "[floppy][td0][local]") {
  const auto dir = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/samcoupe/tosec/x";
  int seen = 0;
  for (const char* name : {"ZZZ-UNK-net_01_td0.td0", "ZZZ-UNK-scads-samcoupearcadedevelopmentsystem_td0.td0"}) {
    if (!std::filesystem::exists(dir / name)) {
      continue;
    }
    ++seen;
    INFO(name);
    const auto d = read_local(dir / name);
    REQUIRE(is_td0(d));
    const auto disk = load_disk_image(d);
    WeakBitRng rng;
    int good = 0;
    for (int c = 0; c < 80; ++c) {
      for (int h = 0; h < 2; ++h) {
        if (const auto t = disk.track(c, h)) {
          for (const auto& s : mfm_format::decode_sectors(*t, rng)) {
            good += s.data_crc_ok && s.data.size() == 512 ? 1 : 0;
          }
        }
      }
    }
    // 80 cylinders, 2 sides, 10 sectors, less one in each dump as recorded: net_01's cylinder 64 side 1
    // has no sector 3, and SCADS's last sector (79/1/10) is a 256-byte one
    CHECK(good == 1599);
    const auto track4 = mfm_format::decode_sectors(*disk.track(4, 0), rng);
    const auto boot = std::find_if(track4.begin(), track4.end(), [](const auto& s) { return s.r == 1; });
    REQUIRE(boot != track4.end());
    std::string sig;
    for (int i = 0; i < 4; ++i) {
      sig.push_back(static_cast<char>(boot->data[static_cast<std::size_t>(256 + i)] & 0x5F));
    }
    CHECK(sig == "BOOT");
  }
  if (seen == 0) {
    SKIP("no TOSEC TD0 images in tests/data/local/samcoupe/tosec/x");
  }
}

TEST_CASE("SAM formats: an SBT file goes onto an MGT disk as a bootable CODE file", "[floppy][sam]") {
  std::vector<std::uint8_t> file(1200);
  for (std::size_t i = 0; i < file.size(); ++i) {
    file[i] = static_cast<std::uint8_t>(i * 7);
  }
  const auto disk = flux_from_sbt(file);
  const auto mgt = mgt_from_flux(disk);
  // the directory's first entry
  CHECK(mgt[0] == 19);
  CHECK(std::string(mgt.begin() + 1, mgt.begin() + 11) == "autoExec  ");
  CHECK(mgt[11] == 0);
  CHECK(mgt[12] == 3);  // 1,209 bytes with the header: three 510-byte sectors
  CHECK(mgt[13] == 4);
  CHECK(mgt[14] == 1);
  CHECK(mgt[15] == 0x07);
  // the file: track 4 sector 1 (.mgt order: cylinder 4's side 0), its header, its data, the links
  const std::size_t first = (4 * 2 * 10) * 512;
  CHECK(mgt[first] == 19);
  CHECK(mgt[first + 1] == (1200 & 0xFF));
  CHECK(mgt[first + 4] == 0x80);
  CHECK(mgt[first + 9] == file[0]);
  CHECK(mgt[first + 510] == 4);  // on to track 4 sector 2
  CHECK(mgt[first + 511] == 2);
  CHECK(mgt[first + 512] == file[501]);
  const std::size_t third = first + 2 * 512;
  CHECK(mgt[third + (1200 - 501 - 510) - 1] == file[1199]);
  CHECK(mgt[third + 510] == 0);  // the last: no link
  CHECK(mgt[third + 511] == 0);
}

TEST_CASE("Disk analysis: an MGT disk's SAMDOS catalogue", "[floppy][sam]") {
  std::vector<std::uint8_t> file(40000, 0x55);
  const auto report = analyse_disk(flux_from_sbt(file));
  CHECK(report.filesystem == "SAMDOS");
  REQUIRE(report.files.size() == 1);
  const auto& f = report.files[0];
  CHECK(f.name == "autoExec");
  CHECK(f.kind == "CODE");
  CHECK(f.length == 40000);
  CHECK(f.address == 32768);
  CHECK(f.size == 79 * 512);  // (40,000 + 9) / 510, rounded up
  CHECK(report.free_bytes == (1560 - 79) * 510);
}

TEST_CASE("Disk analysis: TOSEC's SAM disks and a +D disk list their files (local)", "[floppy][sam][local]") {
  const auto local = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";
  const auto manic = local / "samcoupe/tosec/x/Manic Miner (1992)(Revelation Software).dsk";
  if (std::filesystem::exists(manic)) {
    const auto d = read_local(manic);
    REQUIRE(is_sam_disk(d, manic.filename().string()));
    const auto report = analyse_disk(load_sam_disk(d, manic.filename().string()));
    CHECK(report.filesystem == "SAMDOS");
    REQUIRE(report.files.size() == 5);
    CHECK(report.files[4].name == "AUTOminer");
    CHECK(report.files[4].kind == "BASIC");
    CHECK(report.files[1].system);     // the screen: hidden
    CHECK(report.files[1].read_only);  // and protected
  }
  const auto plusd = local / "mgt/plusd_disc_manager.mgt";
  if (std::filesystem::exists(plusd)) {
    const auto d = read_local(plusd);
    const auto report = analyse_disk(flux_from_mgt(d));
    CHECK(report.filesystem == "G+DOS");
    REQUIRE_FALSE(report.files.empty());
    CHECK(report.files[0].name == "+SYS 2a");
    CHECK(report.files[1].kind == "BASIC");
    CHECK(report.files[1].autostart == 9100);
  }
  // UNI-DOS (TOSEC's, an .img: side 0's tracks, then side 1's): G+DOS's entries with hidden and protected bits, and
  // subdirectories
  const auto unidos = local / "mgt/tosec2023/apps/Uni-Dos (1991)(S.D.).img";
  if (std::filesystem::exists(unidos)) {
    const auto report = analyse_disk(flux_from_mgt(read_local(unidos), true));
    CHECK(report.filesystem == "UNI-DOS");
    REQUIRE(report.files.size() >= 10);
    CHECK(report.files[0].name == "Uni-Dos");
    CHECK(report.files[0].kind == "CODE");
    CHECK(report.files[0].address == 8192);
    CHECK(report.files[1].name == "readme");
    CHECK(report.files[1].read_only);
    CHECK_FALSE(report.files[1].system);
    CHECK(report.files[2].system);  // "readme  _t", hidden
    CHECK(report.files[6].name == "UTILITIES");
    CHECK(report.files[6].kind == "Directory");
  }
  if (!std::filesystem::exists(manic) && !std::filesystem::exists(plusd)) {
    SKIP("no local SAM or +D disks");
  }
}

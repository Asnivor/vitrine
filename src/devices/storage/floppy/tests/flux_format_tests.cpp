// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The flux-level formats: synthetic HFE, SCP, IPF and CT Raw images built from a known track and read
// back, the KryoFlux/HxC stream naming, the LZ4 decoder, and (with local images) real dumps.

#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"
#include "devices/storage/floppy/media/mfm_format.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

using namespace vitrine::devices;

namespace {

std::shared_ptr<const MfmTrack> nine_sector_track(int cyl, std::uint8_t first_id, std::uint8_t fill_base) {
  std::vector<TrackSector> sectors;
  for (int i = 0; i < 9; ++i) {
    TrackSector s;
    s.c = static_cast<std::uint8_t>(cyl);
    s.r = static_cast<std::uint8_t>(first_id + i);
    s.n = 2;
    s.data.resize(512);
    for (int b = 0; b < 512; ++b) {
      s.data[static_cast<std::size_t>(b)] = static_cast<std::uint8_t>(fill_base + i + b);
    }
    sectors.push_back(std::move(s));
  }
  return mfm_format::build_standard_track(sectors);
}

int good_sectors(const MfmTrack& t, int cyl) {
  WeakBitRng rng;
  int good = 0;
  for (const auto& s : mfm_format::decode_sectors(t, rng)) {
    good += s.id_crc_ok && s.data_crc_ok && s.c == cyl && s.size_bytes() == 512 ? 1 : 0;
  }
  return good;
}

void put_be(std::vector<std::uint8_t>& v, std::size_t o, std::uint32_t x) {
  v[o] = static_cast<std::uint8_t>(x >> 24);
  v[o + 1] = static_cast<std::uint8_t>(x >> 16);
  v[o + 2] = static_cast<std::uint8_t>(x >> 8);
  v[o + 3] = static_cast<std::uint8_t>(x);
}
void add_be(std::vector<std::uint8_t>& v, std::uint32_t x) {
  v.resize(v.size() + 4);
  put_be(v, v.size() - 4, x);
}
void add(std::vector<std::uint8_t>& v, std::string_view s) { v.insert(v.end(), s.begin(), s.end()); }

std::vector<std::uint8_t> cells_msb_first(const MfmTrack& t) {
  std::vector<std::uint8_t> out(static_cast<std::size_t>((t.cell_count() + 7) / 8));
  for (int i = 0; i < t.cell_count(); ++i) {
    if (t.cell(i)) {
      out[static_cast<std::size_t>(i / 8)] |= static_cast<std::uint8_t>(0x80 >> (i % 8));
    }
  }
  return out;
}

// A CT Raw image: per track, its revolutions (revolution 0 raw, the rest as literal delta blocks).
std::vector<std::uint8_t> make_ct_raw(const std::vector<std::vector<std::vector<std::uint8_t>>>& tracks) {
  std::vector<std::uint8_t> f;
  add(f, "CAPS");
  add_be(f, 12);
  add_be(f, 0);
  std::uint32_t key = 1;
  for (std::size_t i = 0; i < tracks.size(); ++i) {
    const auto& revs = tracks[i];
    std::vector<std::uint8_t> track;
    add(track, "PACK");
    for (int k = 0; k < 5; ++k) {
      add_be(track, 0);
    }
    track.push_back(static_cast<std::uint8_t>(revs.size()));
    for (const auto& r : revs) {
      track.push_back(static_cast<std::uint8_t>(r.size() >> 8));
      track.push_back(static_cast<std::uint8_t>(r.size()));
    }
    track.insert(track.end(), revs[0].begin(), revs[0].end());
    for (std::size_t r = 1; r < revs.size(); ++r) {  // literal blocks
      track.push_back(static_cast<std::uint8_t>(revs[r].size() >> 8));
      track.push_back(static_cast<std::uint8_t>(revs[r].size()));
      track.insert(track.end(), revs[r].begin(), revs[r].end());
    }
    std::vector<std::uint8_t> density;
    add(density, "PACK");
    for (int k = 0; k < 5; ++k) {
      add_be(density, 0);
    }
    std::vector<std::uint8_t> payload;
    add_be(payload, static_cast<std::uint32_t>(density.size()));
    add_be(payload, static_cast<std::uint32_t>(track.size()));
    payload.insert(payload.end(), density.begin(), density.end());
    payload.insert(payload.end(), track.begin(), track.end());
    add(f, "DATA");
    add_be(f, 28);
    add_be(f, 0);
    add_be(f, static_cast<std::uint32_t>(payload.size()));
    add_be(f, 0);
    add_be(f, 0);
    add_be(f, key);
    f.insert(f.end(), payload.begin(), payload.end());
    add(f, "TRCK");
    add_be(f, 28);
    add_be(f, 0);
    add_be(f, 0);
    add_be(f, static_cast<std::uint32_t>(i));
    add_be(f, 0);
    add_be(f, key);
    key += 2;
  }
  return f;
}

int weak_count(const MfmTrack& t) {
  int n = 0;
  for (int i = 0; i < t.cell_count(); ++i) {
    n += t.weak(i) ? 1 : 0;
  }
  return n;
}

void append_kryoflux_revolution(std::vector<std::uint8_t>& stream, std::size_t& stream_pos,
                                 const MfmTrack& revolution) {
  int previous = -1;
  for (int i = 0; i < revolution.cell_count(); ++i) {
    if (!revolution.cell(i)) {
      continue;
    }
    const int ticks = (i - previous) * 48;
    previous = i;
    if (ticks < 256) {
      stream.push_back(static_cast<std::uint8_t>(ticks));
      ++stream_pos;
    } else {
      stream.push_back(static_cast<std::uint8_t>(0x0C));
      stream.push_back(static_cast<std::uint8_t>(ticks >> 8));
      stream.push_back(static_cast<std::uint8_t>(ticks));
      stream_pos += 3;
    }
  }
}

std::vector<std::uint8_t> make_kryoflux_revolutions(const MfmTrack& first, const MfmTrack& second) {
  std::vector<std::uint8_t> stream;
  std::size_t stream_pos = 0;
  const auto index = [&] {
    stream.insert(stream.end(), {0x0D, 0x02, 12, 0});
    for (int i = 0; i < 12; ++i) {
      stream.push_back(i < 4 ? static_cast<std::uint8_t>(stream_pos >> (8 * i)) : std::uint8_t{0});
    }
  };
  index();
  append_kryoflux_revolution(stream, stream_pos, first);
  index();
  append_kryoflux_revolution(stream, stream_pos, second);
  index();
  stream.insert(stream.end(), {0x0D, 0x0D, 0x0D, 0x0D});
  return stream;
}

std::vector<std::uint8_t> read_local(const char* name) {
  const auto path = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/disks/flux" / name;
  std::ifstream in(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), {}};
}

std::vector<std::uint8_t> kryoflux_track(const MfmTrack& source) {
  std::vector<std::uint8_t> stream{0x0D, 0x01, 0, 0};
  int previous = -1;
  for (int i = 0; i < source.cell_count(); ++i) {
    if (!source.cell(i)) {
      continue;
    }
    const int distance = (i - previous) * 48;
    previous = i;
    if (distance <= 7) {
      stream.push_back(static_cast<std::uint8_t>(0));
      stream.push_back(static_cast<std::uint8_t>(distance));
    } else if (distance >= 14 && distance <= 255) {
      stream.push_back(static_cast<std::uint8_t>(distance));
    } else {
      stream.push_back(static_cast<std::uint8_t>(0x0C));
      stream.push_back(static_cast<std::uint8_t>(distance >> 8));
      stream.push_back(static_cast<std::uint8_t>(distance));
    }
  }
  return stream;
}

} // namespace

TEST_CASE("HFE: LSB-first cells, sides interleaved by half-block", "[floppy][flux]") {
  std::vector<std::uint8_t> hfe(512 * 3);
  std::ranges::copy(std::string_view("HXCPICFE"), hfe.begin());
  hfe[0x009] = 1;  // tracks
  hfe[0x00A] = 2;  // sides
  hfe[0x012] = 1;  // LUT at block 1
  hfe[0x014] = 0;  // write protected
  hfe[0x200] = 2;  // track 0 at block 2...
  hfe[0x203] = 2;  // ...512 bytes long
  hfe[0x400] = 0x01;
  hfe[0x400 + 256] = 0x80;
  const auto disk = flux_from_hfe(hfe);
  CHECK(disk.write_protected);
  const auto s0 = disk.track(0, 0);
  const auto s1 = disk.track(0, 1);
  REQUIRE(s0);
  REQUIRE(s1);
  CHECK(s0->cell(0));
  CHECK_FALSE(s0->cell(1));
  CHECK_FALSE(s1->cell(0));
  CHECK(s1->cell(7));
}

TEST_CASE("HFE: a nine-sector track survives the round trip", "[floppy][flux]") {
  const auto source = nine_sector_track(3, 1, 0x40);
  std::vector<std::uint8_t> side0(static_cast<std::size_t>((source->cell_count() + 7) / 8));
  for (int i = 0; i < source->cell_count(); ++i) {
    if (source->cell(i)) {
      side0[static_cast<std::size_t>(i >> 3)] |= static_cast<std::uint8_t>(1 << (i & 7));
    }
  }
  std::vector<std::uint8_t> blocks;
  for (std::size_t p = 0; p < side0.size(); p += 256) {
    std::vector<std::uint8_t> block(512);
    std::copy_n(side0.begin() + static_cast<std::ptrdiff_t>(p), std::min<std::size_t>(256, side0.size() - p), block.begin());
    blocks.insert(blocks.end(), block.begin(), block.end());
  }
  std::vector<std::uint8_t> hfe(1024 + blocks.size());
  std::ranges::copy(std::string_view("HXCPICFE"), hfe.begin());
  hfe[0x009] = 4;
  hfe[0x00A] = 1;
  hfe[0x012] = 1;
  hfe[0x014] = 0xFF;
  const std::size_t lut = 512 + 3 * 4;
  hfe[lut] = 2;
  hfe[lut + 2] = static_cast<std::uint8_t>(blocks.size());
  hfe[lut + 3] = static_cast<std::uint8_t>(blocks.size() >> 8);
  std::ranges::copy(blocks, hfe.begin() + 1024);
  const auto disk = load_disk_image(hfe);
  CHECK_FALSE(disk.write_protected);
  const auto t = disk.track(3, 0);
  REQUIRE(t);
  CHECK(good_sectors(*t, 3) == 9);
}

// One track, its cells that long, as an SCP of cylinder 2.
std::vector<std::uint8_t> scp_of(const MfmTrack& track, int cell_ns) {
  std::vector<std::uint8_t> flux;
  std::uint32_t transitions = 0;
  int prev = -1;
  for (int i = 0; i < track.cell_count(); ++i) {
    if (!track.cell(i)) {
      continue;
    }
    const auto ticks = static_cast<std::uint32_t>((i - prev) * cell_ns / 25);
    prev = i;
    flux.push_back(static_cast<std::uint8_t>(ticks >> 8));
    flux.push_back(static_cast<std::uint8_t>(ticks));
    ++transitions;
  }
  constexpr int kSlot = 4;  // physical slot: cylinder 2, side 0
  const std::size_t tdh = 0x10 + 168 * 4;
  std::vector<std::uint8_t> scp(tdh + 16 + flux.size());
  scp[0] = 'S';
  scp[1] = 'C';
  scp[2] = 'P';
  scp[0x05] = 1;
  scp[0x06] = kSlot;
  scp[0x07] = kSlot;
  scp[0x0A] = 1;
  const auto le = [&](std::size_t o, std::uint32_t v) {
    for (int k = 0; k < 4; ++k) {
      scp[o + static_cast<std::size_t>(k)] = static_cast<std::uint8_t>(v >> (8 * k));
    }
  };
  le(0x10 + kSlot * 4, static_cast<std::uint32_t>(tdh));
  scp[tdh] = 'T';
  scp[tdh + 1] = 'R';
  scp[tdh + 2] = 'K';
  scp[tdh + 3] = kSlot;
  le(tdh + 8, transitions);
  le(tdh + 12, 16);
  std::ranges::copy(flux, scp.begin() + static_cast<std::ptrdiff_t>(tdh + 16));
  return scp;
}

TEST_CASE("SCP: flux from a known track decodes all its sectors", "[floppy][flux]") {
  // double density, high density, and high density written at 360 rpm and captured at 300
  for (const int cell_ns : {2000, 1000, 1200}) {
    CAPTURE(cell_ns);
    const auto disk = load_disk_image(scp_of(*nine_sector_track(2, 1, 0x10), cell_ns));
    const auto t = disk.track(2, 0);
    REQUIRE(t);
    CHECK(good_sectors(*t, 2) == 9);
  }
}

TEST_CASE("IPF: a synthetic image rolls into cells, fuzzy elements weak", "[floppy][flux]") {
  std::vector<std::uint8_t> f;
  const auto record = [&](std::string_view type, const std::vector<std::uint8_t>& body) {
    add(f, type);
    add_be(f, static_cast<std::uint32_t>(12 + body.size()));
    add_be(f, 0);  // CRC: not checked
    f.insert(f.end(), body.begin(), body.end());
  };
  record("CAPS", {});
  record("INFO", std::vector<std::uint8_t>(84));
  std::vector<std::uint8_t> imge(68);
  put_be(imge, 28, 160);  // data bits
  put_be(imge, 40, 2);    // blocks
  put_be(imge, 52, 100);  // data key
  record("IMGE", imge);
  // block 0 (sizes in bits): Sync 16 = 4489, Data 16 = AA 55, Fuzzy 8; block 1: Data 8 = FF
  const std::vector<std::uint8_t> stream0{0x21, 0x10, 0x44, 0x89, 0x22, 0x10, 0xAA, 0x55, 0x25, 0x08, 0x00};
  const std::vector<std::uint8_t> stream1{0x22, 0x08, 0xFF, 0x00};
  std::vector<std::uint8_t> extra(64 + stream0.size() + stream1.size());
  const auto desc = [&](std::size_t o, std::uint32_t data_bits, std::uint32_t offset) {
    put_be(extra, o, data_bits);
    put_be(extra, o + 16, 1);     // MFM
    put_be(extra, o + 20, 0x04);  // sizes in bits
    put_be(extra, o + 28, offset);
  };
  desc(0, 160, 64);
  desc(32, 8, static_cast<std::uint32_t>(64 + stream0.size()));
  std::ranges::copy(stream0, extra.begin() + 64);
  std::ranges::copy(stream1, extra.begin() + 64 + static_cast<std::ptrdiff_t>(stream0.size()));
  add(f, "DATA");
  add_be(f, 28);
  add_be(f, 0);
  add_be(f, static_cast<std::uint32_t>(extra.size()));
  add_be(f, static_cast<std::uint32_t>(extra.size() * 8));
  add_be(f, 0);
  add_be(f, 100);
  f.insert(f.end(), extra.begin(), extra.end());

  REQUIRE(is_ipf(f));
  CHECK_FALSE(is_ct_raw(f));
  const auto disk = load_disk_image(f);
  const auto t = disk.track(0, 0);
  REQUIRE(t);
  REQUIRE(t->cell_count() == 16 + 16 + 8 + 8);
  CHECK(t->window16(0) == 0x4489);
  CHECK(t->window16(16) == 0xAA55);
  for (int i = 32; i < 40; ++i) {
    CHECK(t->weak(i));
  }
  CHECK_FALSE(t->weak(40));
  CHECK_FALSE(is_ipf(std::vector<std::uint8_t>{'M', 'V', 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}));
}

TEST_CASE("CT Raw: tracks round-trip, and are told apart from IPF", "[floppy][flux]") {
  const auto image = make_ct_raw({{cells_msb_first(*nine_sector_track(0, 0x41, 0))}, {cells_msb_first(*nine_sector_track(1, 0x41, 0))}});
  REQUIRE(is_ct_raw(image));
  CHECK_FALSE(is_ipf(image));
  CHECK(is_known_disk_image(image));
  const auto disk = load_disk_image(image);
  CHECK(disk.cylinders() == 2);
  CHECK(disk.sides() == 1);
  const auto t = disk.track(0, 0);
  REQUIRE(t);
  CHECK(good_sectors(*t, 0) == 9);
  CHECK(weak_count(*t) == 0);

  const std::string sentence = "this is not a disk image, it is a sentence";
  CHECK_FALSE(is_known_disk_image(std::vector<std::uint8_t>(sentence.begin(), sentence.end())));
}

TEST_CASE("CT Raw: weak cells where revolutions differ, none where they agree", "[floppy][flux]") {
  const auto stable = cells_msb_first(*nine_sector_track(0, 0x41, 0));
  auto unstable = stable;
  for (const auto at : {stable.size() / 5, stable.size() * 2 / 5, stable.size() * 3 / 5}) {
    for (std::size_t i = 0; i < 8; ++i) {
      unstable[at + i] ^= 0xFF;
    }
  }
  const auto weak_disk = load_disk_image(make_ct_raw({{stable, unstable, stable, unstable}}));
  const auto t = weak_disk.track(0, 0);
  REQUIRE(t);
  const int weak = weak_count(*t);
  CHECK(weak > 0);
  CHECK(weak <= 3 * 8 * 8);  // only what was made to differ: the alignment holds
  WeakBitRng rng(1);
  const auto first = mfm_format::decode_sectors(*t, rng);
  CHECK(first.size() == 9);  // the mask leaves the sync marks alone
  const auto second = mfm_format::decode_sectors(*t, rng);
  bool any_differ = false;
  for (std::size_t i = 0; i < first.size() && i < second.size(); ++i) {
    any_differ = any_differ || first[i].data != second[i].data;
  }
  CHECK(any_differ);

  const auto stable_disk = load_disk_image(make_ct_raw({{stable, stable, stable, stable, stable}}));
  CHECK(weak_count(*stable_disk.track(0, 0)) == 0);

  // A quarter of the track unstable is a failed alignment: the mask is dropped, not shipped.
  auto wild = stable;
  for (std::size_t i = stable.size() / 2; i < stable.size() * 3 / 4; ++i) {
    wild[i] ^= 0xFF;
  }
  const auto wild_disk = load_disk_image(make_ct_raw({{stable, wild}}));
  CHECK(weak_count(*wild_disk.track(0, 0)) == 0);
  CHECK(good_sectors(*wild_disk.track(0, 0), 0) == 9);
}

TEST_CASE("CT Raw: a stray sync in one revolution's gap doesn't misalign the others", "[floppy][flux]") {
  // Chase HQ's track 9: revolution 0 has a stray A1 before its first ID, another revolution one at its
  // end; the counts match, and pairing marks by count compared the ID with a data mark and made it weak.
  const auto stable = cells_msb_first(*nine_sector_track(0, 0x41, 0));
  const auto with_stray = [&](std::size_t at) {
    auto r = stable;
    r[at] = 0x44;  // an A1 sync, in the gap
    r[at + 1] = 0x89;
    r[at + 2] = 0x2A;
    return r;
  };
  const auto disk = load_disk_image(make_ct_raw({{with_stray(8), stable, stable, stable, with_stray(stable.size() - 12)}}));
  const auto t = disk.track(0, 0);
  REQUIRE(t);
  CHECK(weak_count(*t) <= 3 * 8);  // the strays' own cells at most: no ID or data field made weak
  CHECK(good_sectors(*t, 0) == 9);
}

TEST_CASE("Flux stream sets: track file names, packing, and one track alone refused", "[floppy][flux]") {
  const std::vector<std::uint8_t> kf{0x0D, 0x04, 0x00, 0x00, 0x0E, 0x0E, 0x0E, 0x0E};
  int cyl = -1;
  int side = -1;
  CHECK(parse_flux_stream_name("dump/Track07.1.raw", kf, cyl, side));
  CHECK(cyl == 7);
  CHECK(side == 1);
  CHECK(parse_flux_stream_name("track123.0.raw", kf, cyl, side));
  CHECK(cyl == 123);
  CHECK(parse_flux_stream_name("Detana!! TwinBee[X68000](1of2)56.0.raw", kf, cyl, side)); // a dump's own name
  CHECK(cyl == 56);
  CHECK(side == 0);
  CHECK_FALSE(parse_flux_stream_name("disk7.0.raw", kf, cyl, side));
  CHECK_FALSE(parse_flux_stream_name("track07.2.raw", kf, cyl, side));
  CHECK_FALSE(parse_flux_stream_name("track07.1.hxcstream", kf, cyl, side));  // not an HxC stream
  CHECK_FALSE(parse_flux_stream_name("game.raw", kf, cyl, side));

  const auto set = pack_flux_stream_set({{1, 0, kf}, {0, 1, kf}, {0, 0, kf}});
  CHECK(is_flux_stream_set(set));
  CHECK(is_known_disk_image(set));
  CHECK_THROWS_AS(load_disk_image(kf), DiskFormatError);
}

TEST_CASE("Flux stream sets: an 80-track dump of 40 tracks uses every second cylinder", "[floppy][flux]") {
  std::vector<FluxStreamTrack> duplicate_tracks;
  for (int cylinder = 0; cylinder < 40; ++cylinder) {
    const auto source = nine_sector_track(cylinder, 1, 0x40);
    const auto stream = kryoflux_track(*source);
    duplicate_tracks.push_back({cylinder * 2, 0, stream});
    duplicate_tracks.push_back({cylinder * 2 + 1, 0, stream});
  }
  const auto duplicate_set = pack_flux_stream_set(std::move(duplicate_tracks));
  const auto duplicate_disk = load_disk_image(duplicate_set);
  CHECK(duplicate_disk.cylinders() == 40);
  CHECK(duplicate_disk.sides() == 1);
  REQUIRE(duplicate_disk.track(39, 0));
  CHECK(good_sectors(*duplicate_disk.track(39, 0), 39) == 9);

  std::vector<FluxStreamTrack> eighty_tracks;
  for (int cylinder = 0; cylinder < 80; ++cylinder) {
    const auto source = nine_sector_track(cylinder, 1, 0x40);
    eighty_tracks.push_back({cylinder, 0, kryoflux_track(*source)});
  }
  const auto eighty_set = pack_flux_stream_set(std::move(eighty_tracks));
  const auto eighty_disk = load_disk_image(eighty_set);
  CHECK(eighty_disk.cylinders() == 80);
  REQUIRE(eighty_disk.track(79, 0));
  CHECK(good_sectors(*eighty_disk.track(79, 0), 79) == 9);
}

TEST_CASE("LZ4 blocks decode literals and overlapping matches", "[floppy][flux]") {
  // "abc" then a match of 6 at offset 3 (abcabc), then literals "!"
  const std::vector<std::uint8_t> block{0x32, 'a', 'b', 'c', 0x03, 0x00, 0x10, '!'};
  const auto out = lz4_block_decode(block, 10);
  CHECK(std::string(out.begin(), out.end()) == "abcabcabc!");
  CHECK_THROWS_AS(lz4_block_decode(std::vector<std::uint8_t>{0x10, 'a', 0x05, 0x00}, 10), DiskFormatError);
}

// Hidden: separating these dumps' flux takes minutes in a Debug build. Run in Release:
//   vitrine_tests "[flux-dumps]"
TEST_CASE("Real flux dumps decode (local)", "[.][floppy][flux-dumps][local]") {
  const auto dir = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/disks/flux";
  std::error_code ec;
  if (!std::filesystem::is_directory(dir, ec)) {
    SKIP("no local flux dumps in tests/data/local/disks/flux");
  }
  SECTION("Midnight Resistance IPF: Speedlock's oversized deleted sector on track 1") {
    const auto bytes = read_local("Midnight Resistance (1990)(Ocean)(48K-128K).ipf");
    if (bytes.empty()) {
      SKIP("not present");
    }
    const auto disk = load_disk_image(bytes);
    REQUIRE(disk.track(0, 0));
    CHECK(good_sectors(*disk.track(0, 0), 0) == 9);
    WeakBitRng rng;
    const auto t1 = mfm_format::decode_sectors(*disk.track(1, 0), rng);
    const auto prot = std::ranges::find_if(t1, [](const DecodedSector& s) { return s.r == 0xC1; });
    REQUIRE(prot != t1.end());
    CHECK(prot->n == 6);
    CHECK(prot->id_crc_ok);
    CHECK(prot->deleted);
    REQUIRE(prot->data.size() >= 5);
    CHECK(std::vector<std::uint8_t>(prot->data.begin(), prot->data.begin() + 5) ==
          std::vector<std::uint8_t>{0x09, 0x8C, 0xD4, 0x84, 0x20});
  }
  SECTION("Pipe Mania SCP and HFE: track 0 reads") {
    // The SCP came from a suspect drive: its first track's IDs say cylinder 1 and about half its data
    // fields fail their CRC. The decoder still has to find every sector's ID.
    if (const auto scp = read_local("Pipe_Mania_Side_A-try1.scp"); !scp.empty()) {
      const auto disk = load_disk_image(scp);
      REQUIRE(disk.track(0, 0));
      WeakBitRng rng;
      const auto sectors = mfm_format::decode_sectors(*disk.track(0, 0), rng);
      CHECK(std::ranges::count_if(sectors, [](const DecodedSector& s) { return s.id_crc_ok; }) == 9);
    }
    if (const auto hfe = read_local("Pipe_Mania_Side_AAAAAAAAA-try1_scp.hfe"); !hfe.empty()) {
      const auto disk = load_disk_image(hfe);
      REQUIRE(disk.track(0, 0));
      CHECK(good_sectors(*disk.track(0, 0), 0) == 9);
    }
  }
  SECTION("CT Raw (Atari ST dump): every track loads") {
    const auto bytes = read_local("AddamsFamily_Ocean_Disk1of1_AtariST_Dump2.ctr");
    if (bytes.empty()) {
      SKIP("not present");
    }
    REQUIRE(is_ct_raw(bytes));
    const auto disk = load_disk_image(bytes);
    CHECK(disk.cylinders() >= 80);
    REQUIRE(disk.track(0, 0));
    WeakBitRng rng;
    CHECK_FALSE(mfm_format::decode_sectors(*disk.track(0, 0), rng).empty());
  }
}

TEST_CASE("Flux timing: the data separator keeps how long a slow sector took", "[floppy][flux]") {
  const auto track = nine_sector_track(1, 1, 0x20);
  // the flux of the track, with its second half written 3% slow
  const int half = track->cell_count() / 2;
  std::vector<std::int64_t> flux;
  int prev = -1;
  for (int i = 0; i < track->cell_count(); ++i) {
    if (!track->cell(i)) {
      continue;
    }
    flux.push_back(static_cast<std::int64_t>(i - prev) * (i < half ? 2000 : 2060));
    prev = i;
  }
  int count = 0;
  std::vector<std::uint32_t> timing;
  auto packed = flux_to_cells(flux, kDefaultCellTimeNs, count, &timing);
  const MfmTrack decoded(std::move(packed), count, {}, std::move(timing));
  REQUIRE(decoded.has_timing());
  REQUIRE(good_sectors(decoded, 1) == 9);
  // every stride's entry is there: none is skipped where an interval ends on a boundary
  const auto& table = decoded.timing();
  REQUIRE(table.size() ==
          static_cast<std::size_t>((count + MfmTrack::kTimingStride - 1) / MfmTrack::kTimingStride + 1));
  for (std::size_t i = 0; i + 2 < table.size(); ++i) {
    const auto step = table[i + 1] - table[i];
    REQUIRE(step > 64 * 1900);
    REQUIRE(step < 64 * 2160);
  }
  WeakBitRng rng;
  const auto locations = mfm_format::decode_sector_locations(decoded, rng);
  REQUIRE(locations.size() == 9);
  constexpr int kSectorCells = 512 * 16;
  const auto first =
      decoded.span_ns(locations.front().data_start_cell, locations.front().data_start_cell + kSectorCells);
  const auto last = decoded.span_ns(locations.back().data_start_cell, locations.back().data_start_cell + kSectorCells);
  CHECK(first > kSectorCells * 1990LL);
  CHECK(first < kSectorCells * 2010LL);
  CHECK(last > kSectorCells * 2040LL);
  CHECK(last < kSectorCells * 2080LL);
  // across the index: one revolution's time plus the start of the next
  CHECK(decoded.span_ns(count - 64, count + 64) == decoded.span_ns(count - 64, count) + decoded.span_ns(0, 64));
  CHECK(decoded.span_ns(0, count) == static_cast<std::int64_t>(table.back()));
}

TEST_CASE("HFE: a run of cells with no flux reads as weak", "[floppy][flux]") {
  std::vector<std::uint8_t> hfe(512 * 3);
  std::ranges::copy(std::string_view("HXCPICFE"), hfe.begin());
  hfe[0x009] = 2; // tracks
  hfe[0x00A] = 1; // sides
  hfe[0x012] = 1; // LUT at block 1
  hfe[0x014] = 0xFF;
  hfe[0x200] = 2; // track 0 at block 2, 512 bytes
  hfe[0x203] = 2;
  // track 0: MFM-like cells (a transition every other cell), with 16 cells of no flux at 80..95
  std::fill_n(hfe.begin() + 0x400, 256, 0x55);
  hfe[0x400 + 10] = 0;
  hfe[0x400 + 11] = 0;
  // track 1 has no LUT entry, and an all-zero track would stay as it is (unformatted)
  const auto disk = flux_from_hfe(hfe);
  const auto t = disk.track(0, 0);
  REQUIRE(t);
  // 0x55 ends each byte on a zero cell (bit 7), so the run is cells 79..95
  for (int i = 0; i < t->cell_count(); ++i) {
    INFO("cell " << i);
    CHECK(t->weak(i) == (i >= 79 && i <= 95));
  }
}

TEST_CASE("HxC's MFM file: each side's cells by themselves, the other way round", "[floppy]") {
  std::vector<std::uint8_t> image(1024);
  std::ranges::copy(std::string_view("HXCMFM"), image.begin());
  image[7] = 1;   // cylinders
  image[9] = 2;   // sides
  image[15] = 32; // the list
  const auto entry = [&](std::size_t at, std::uint8_t side, std::uint8_t length, std::uint8_t offset_high) {
    image[at + 2] = side;
    image[at + 3] = length;
    image[at + 8] = offset_high;
  };
  entry(32, 0, 4, 2);
  entry(43, 1, 2, 3);
  image[0x200] = 0x44; // 0100 0100, first bit first
  image[0x201] = 0x89;
  image[0x300] = 0x80;
  image[0x301] = 0x01;
  REQUIRE(is_known_disk_image(image));
  const auto disk = load_disk_image(image);
  const auto front = disk.track(0, 0);
  REQUIRE(front != nullptr);
  CHECK(front->cell_count() == 32);
  CHECK_FALSE(front->cell(0));
  CHECK(front->cell(1));
  CHECK(front->cell(5));
  CHECK(front->cell(8));
  CHECK(front->cell(15));
  const auto back = disk.track(0, 1);
  REQUIRE(back != nullptr);
  CHECK(back->cell_count() == 16);
  CHECK(back->cell(0));
  CHECK_FALSE(back->cell(1));

  SECTION("a track past the end is left out") {
    image[43 + 9] = 1;
    CHECK(load_disk_image(image).track(0, 1) == nullptr);
  }
}

TEST_CASE("HFE v3: the cells' times, the index and noise among the cells", "[floppy][flux]") {
  const auto track = nine_sector_track(0, 1, 0x20);
  const auto& cells = track->packed_cells();
  const std::size_t half = cells.size() / 2;
  // Cells of 73/36 microseconds, the track's second half and some noise first, and then the index.
  std::vector<std::uint8_t> side{0x4F, 0x92};
  side.insert(side.end(), cells.begin() + static_cast<std::ptrdiff_t>(half), cells.end());
  side.push_back(0x2F);                        // noise
  side.insert(side.end(), {0xCF, 0x20, 0xF0}); // four bits skipped: four ones that aren't a command
  side.push_back(0x0F);                        // nothing
  side.push_back(0x8F);                        // the index
  side.insert(side.end(), cells.begin(), cells.begin() + static_cast<std::ptrdiff_t>(half));
  while (side.size() % 256 != 0) {
    side.push_back(0x0F);
  }
  std::vector<std::uint8_t> hfe(1024, 0xFF);
  std::ranges::copy(std::string_view("HXCHFEV3"), hfe.begin());
  hfe[0x009] = 1;
  hfe[0x00A] = 1;
  hfe[0x012] = 1;
  hfe[0x013] = 0;
  hfe[0x200] = 2;
  hfe[0x201] = 0;
  hfe[0x202] = static_cast<std::uint8_t>(side.size() * 2);
  hfe[0x203] = static_cast<std::uint8_t>(side.size() * 2 >> 8);
  for (std::size_t at = 0; at < side.size(); at += 256) {
    hfe.insert(hfe.end(), side.begin() + static_cast<std::ptrdiff_t>(at),
               side.begin() + static_cast<std::ptrdiff_t>(at + 256));
    hfe.resize(hfe.size() + 256);
  }
  REQUIRE(is_flux_image(hfe));
  const auto disk = flux_from_hfe(hfe);
  const auto read = disk.track(0, 0);
  REQUIRE(read);
  CHECK(read->cell_count() == static_cast<int>(cells.size() * 8) + 12);
  CHECK(good_sectors(*read, 0) == 9);
  REQUIRE(read->has_timing());
  CHECK(read->timing()[1] == 129'777); // 64 cells
  CHECK(read->cell(read->cell_count() - 1));
  int noisy = 0;
  for (int i = static_cast<int>(half * 8); i < read->cell_count(); ++i) {
    noisy += read->weak(i) ? 1 : 0;
  }
  CHECK(noisy >= 8);
}

TEST_CASE("KryoFlux: a stream can begin with the index", "[floppy][flux]") {
  for (const std::uint8_t kind : {0x01, 0x02, 0x03, 0x04}) {
    CHECK(is_kryoflux_stream(std::vector<std::uint8_t>{0x0D, kind, 8, 0, 0, 0, 0, 0}));
  }
  CHECK_FALSE(is_kryoflux_stream(std::vector<std::uint8_t>{0x0D, 0x0A, 8, 0, 0, 0, 0, 0}));
}

TEST_CASE("KryoFlux: several revolutions mark differing bad-sector bytes weak", "[floppy][flux]") {
  std::vector<TrackSector> sectors;
  for (int i = 0; i < 9; ++i) {
    TrackSector sector;
    sector.c = 0;
    sector.r = static_cast<std::uint8_t>(i + 1);
    sector.n = 2;
    sector.data.resize(512, static_cast<std::uint8_t>(0x40 + i));
    sectors.push_back(std::move(sector));
  }
  sectors[1].data_crc_error = true;
  const auto first = mfm_format::build_standard_track(sectors);

  sectors[1].data[0] ^= 0xFF;
  sectors[1].data[1] = 0;
  const auto second = mfm_format::build_standard_track(sectors);

  const auto stream = make_kryoflux_revolutions(*first, *second);
  REQUIRE(is_kryoflux_stream(stream));
  const auto decoded = decode_kryoflux_track(stream);
  REQUIRE(decoded);
  CHECK(good_sectors(*decoded, 0) == 8);
  CHECK(weak_count(*decoded) > 0);
  CHECK(weak_count(*decoded) <= 512);
}

TEST_CASE("MFM track: cells and marks are found the same however they are read", "[floppy][flux]") {
  WeakBitRng rng;
  std::uint32_t seed = 1;
  const auto next = [&seed] {
    seed = seed * 1664525U + 1013904223U;
    return seed >> 16;
  };
  for (int count : {1, 15, 16, 17, 63, 64, 65, 200, 1000, 1001, 1007}) {
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>((count + 7) / 8));
    for (auto& byte : bytes) {
      byte = static_cast<std::uint8_t>(next());
    }
    // A sync somewhere, perhaps across the end
    const int at = static_cast<int>(next()) % count;
    for (int cell = 0; cell < 16; ++cell) {
      const auto place = static_cast<std::size_t>((at + cell) % count);
      const int set = MfmTrackWriter::kSyncA1 >> (15 - cell) & 1;
      bytes[place / 8] = static_cast<std::uint8_t>((bytes[place / 8] & ~(1 << place % 8)) | set << place % 8);
    }
    const MfmTrack track(bytes, count);
    const auto window = [&](int pos) {
      unsigned cells = 0;
      for (int i = 0; i < 16; ++i) {
        cells = cells << 1 | (track.cell((pos + i) % count) ? 1U : 0U);
      }
      return cells;
    };
    MfmTrackReader reader(track, rng);
    int wrong = 0;
    for (int pos = 0; pos < count; ++pos) {
      wrong += track.window16(pos) != window(pos) ? 1 : 0;
      unsigned byte = 0;
      for (int bit = 0; bit < 8; ++bit) {
        byte = byte << 1 | (track.cell((pos + 1 + bit * 2) % count) ? 1U : 0U);
      }
      wrong += reader.read_byte_at(pos) != byte ? 1 : 0;
      int passed = 0;
      while (passed < count && window((pos + passed) % count) != MfmTrackWriter::kSyncA1) {
        ++passed;
      }
      wrong += track.cells_until(MfmTrackWriter::kSyncA1, pos) != (passed < count ? passed : -1) ? 1 : 0;
    }
    CAPTURE(count);
    CHECK(wrong == 0);
  }
}

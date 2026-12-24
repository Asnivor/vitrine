// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/controllers/upd765/upd765.h"
#include "devices/storage/floppy/controllers/wd1793/wd1793.h"
#include "devices/storage/floppy/formats/acorn/acorn_formats.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/media/fm_format.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <vector>

using namespace vitrine;
using namespace vitrine::devices;

namespace {

std::vector<std::uint8_t> pattern(int size, int seed) {
  std::vector<std::uint8_t> v(static_cast<std::size_t>(size));
  for (int i = 0; i < size; ++i) {
    v[static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(i * 7 + seed * 13);
  }
  return v;
}

// A standard (non-extended) +3 DSK: `tracks` tracks of 9 x 512-byte sectors &01-&09.
std::vector<std::uint8_t> make_dsk(int tracks) {
  std::vector<std::uint8_t> d(0x100);
  const char* ident = "MV - CPCEMU Disk-File\r\nDisk-Info\r\n";
  std::copy(ident, ident + 34, d.begin());
  d[0x30] = static_cast<std::uint8_t>(tracks);
  d[0x31] = 1;
  const int track_size = 0x100 + 9 * 512;
  d[0x32] = static_cast<std::uint8_t>(track_size & 0xFF);
  d[0x33] = static_cast<std::uint8_t>(track_size >> 8);
  for (int t = 0; t < tracks; ++t) {
    std::vector<std::uint8_t> ti(0x100);
    const char* tid = "Track-Info\r\n";
    std::copy(tid, tid + 12, ti.begin());
    ti[0x10] = static_cast<std::uint8_t>(t);
    ti[0x14] = 2;  // N
    ti[0x15] = 9;
    ti[0x16] = 0x52;
    ti[0x17] = 0xE5;
    for (int s = 0; s < 9; ++s) {
      ti[static_cast<std::size_t>(0x18 + s * 8)] = static_cast<std::uint8_t>(t);
      ti[static_cast<std::size_t>(0x18 + s * 8 + 2)] = static_cast<std::uint8_t>(1 + s);
      ti[static_cast<std::size_t>(0x18 + s * 8 + 3)] = 2;
    }
    d.insert(d.end(), ti.begin(), ti.end());
    for (int s = 0; s < 9; ++s) {
      const auto data = pattern(512, t * 16 + s);
      d.insert(d.end(), data.begin(), data.end());
    }
  }
  return d;
}

// Drives a uPD765 as a polling host does (the +3 has no DMA and no interrupt).
struct Upd765Rig {
  Upd765 fdc;
  FloppyDrive drive{FloppyDriveProfile::kEme150};

  explicit Upd765Rig(FluxDisk disk) {
    drive.disk = std::make_shared<FluxDisk>(std::move(disk));
    drive.motor_on = true;
    fdc.drives[0] = &drive;
    fdc.configure_timing(3'546'900);
    run(3'546'900 * 2);  // spin up
  }
  void run(std::int64_t cycles) {
    for (std::int64_t c = 0; c < cycles; c += 16) {
      fdc.clock(16);
    }
  }
  // Waits for RQM with the given direction; false on timeout.
  bool wait_rqm(bool to_cpu, std::int64_t limit = 3'546'900LL * 3) {
    for (std::int64_t c = 0; c < limit; c += 16) {
      const auto msr = fdc.read_status();
      if ((msr & 0x80) != 0 && ((msr & 0x40) != 0) == to_cpu) {
        return true;
      }
      fdc.clock(16);
    }
    return false;
  }
  void command(std::initializer_list<std::uint8_t> bytes) {
    for (const auto b : bytes) {
      REQUIRE(wait_rqm(false));
      fdc.write_data(b);
    }
  }
  // Execution-phase bytes then the result.
  std::vector<std::uint8_t> read_exec(std::size_t n) {
    std::vector<std::uint8_t> out;
    for (std::size_t i = 0; i < n; ++i) {
      REQUIRE(wait_rqm(true));
      if ((fdc.read_status() & 0x20) == 0) {
        break;  // execution is over
      }
      out.push_back(fdc.read_data());
    }
    return out;
  }
  std::vector<std::uint8_t> result() {
    std::vector<std::uint8_t> r;
    while (wait_rqm(true, 3'546'900LL * 3) && (fdc.read_status() & 0x10) != 0) {
      r.push_back(fdc.read_data());
      if ((fdc.read_status() & 0x10) == 0) {
        break;
      }
    }
    return r;
  }
  void seek(int cyl) {
    command({0x0F, 0x00, static_cast<std::uint8_t>(cyl)});
    for (int tries = 0; tries < 100; ++tries) {
      run(3'546'900 / 100);
      command({0x08});
      const auto r = result();
      if (r.size() == 2 && (r[0] & 0x20) != 0) {
        REQUIRE(r[1] == cyl);
        return;
      }
    }
    FAIL("seek did not complete");
  }
};

} // namespace

TEST_CASE("MFM tracks round-trip their sectors", "[floppy]") {
  std::vector<TrackSector> secs;
  for (int s = 0; s < 9; ++s) {
    TrackSector ts;
    ts.c = 3;
    ts.r = static_cast<std::uint8_t>(0xC1 + s);
    ts.n = 2;
    ts.data = pattern(512, s);
    ts.deleted = s == 4;
    ts.data_crc_error = s == 6;
    secs.push_back(std::move(ts));
  }
  const auto track = mfm_format::build_standard_track(secs);
  WeakBitRng rng;
  const auto back = mfm_format::decode_sectors(*track, rng);
  REQUIRE(back.size() == 9);
  for (int s = 0; s < 9; ++s) {
    const auto& d = back[static_cast<std::size_t>(s)];
    CHECK(d.c == 3);
    CHECK(d.r == 0xC1 + s);
    CHECK(d.id_crc_ok);
    CHECK(d.data == pattern(512, s));
    CHECK(d.deleted == (s == 4));
    CHECK(d.data_crc_ok == (s != 6));
  }
}

TEST_CASE("A sector whose ID lies in another's data is found", "[floppy]") {
  // As on Cameltry's first cylinder on the FM Towns: a decoy of 1024 bytes with the real sector 1 inside it.
  MfmTrackWriter w;
  const auto header = [&](std::uint8_t r, std::uint8_t n) {
    for (int i = 0; i < 3; ++i) {
      w.write_sync_a1();
    }
    w.write_byte(0xFE);
    const auto crc = mfm_format::id_field_crc(1, 0, r, n);
    for (const int b : std::initializer_list<int>{1, 0, r, n, crc >> 8, crc & 0xFF}) {
      w.write_byte(static_cast<std::uint8_t>(b));
    }
    w.write_bytes(0x4E, 22);
    w.write_bytes(0x00, 12);
    for (int i = 0; i < 3; ++i) {
      w.write_sync_a1();
    }
    w.write_byte(0xFB);
  };
  w.write_bytes(0x4E, 60);
  w.write_bytes(0x00, 12);
  header(0xF7, 3);
  w.write_bytes(0x4E, 100);
  w.write_bytes(0x00, 12);
  header(1, 1);
  const std::vector<std::uint8_t> data(256, 0x5A);
  w.write_bytes(data);
  unsigned crc = 0xCDB4; // after three A1s
  const auto add = [&](unsigned byte) {
    crc ^= byte << 8;
    for (int bit = 0; bit < 8; ++bit) {
      crc = ((crc & 0x8000) != 0 ? crc << 1 ^ 0x1021 : crc << 1) & 0xFFFF;
    }
  };
  add(0xFB);
  std::ranges::for_each(data, add);
  w.write_byte(static_cast<std::uint8_t>(crc >> 8));
  w.write_byte(static_cast<std::uint8_t>(crc));
  w.write_bytes(0x4E, 1500);
  const auto track = w.build();
  WeakBitRng rng(1);
  const auto sectors = mfm_format::decode_sectors(*track, rng);
  REQUIRE(sectors.size() == 2);
  CHECK(sectors[0].r == 0xF7);
  CHECK_FALSE(sectors[0].data_crc_ok);
  CHECK(sectors[1].r == 1);
  CHECK(sectors[1].data_crc_ok);
  CHECK(sectors[1].data == data);
}

TEST_CASE("Weak sectors read differently each time", "[floppy]") {
  TrackSector ts;
  ts.r = 1;
  ts.n = 1;
  auto a = pattern(256, 1);
  auto b = a;
  for (int i = 0x40; i < 0x60; ++i) {
    b[static_cast<std::size_t>(i)] ^= 0xFF;
  }
  ts.weak_copies = {a, b};
  const auto track = mfm_format::build_standard_track({ts});
  WeakBitRng rng(42);
  const auto r1 = mfm_format::decode_sectors(*track, rng);
  const auto r2 = mfm_format::decode_sectors(*track, rng);
  REQUIRE(r1.size() == 1);
  CHECK(std::equal(r1[0].data.begin(), r1[0].data.begin() + 0x40, a.begin()));
  CHECK(r1[0].data != r2[0].data);
}

TEST_CASE("Weak cells read evenly unless the drive's noise is set to favour ones", "[floppy]") {
  constexpr int kDraws = 16000;
  const auto ones = [](WeakBitRng rng) {
    int count = 0;
    for (int i = 0; i < kDraws; ++i) {
      count += rng.noise_bit() ? 1 : 0;
    }
    return count;
  };
  WeakBitRng even(42);
  CHECK(ones(even) > 7600);
  CHECK(ones(even) < 8400);
  WeakBitRng noisy(42);
  noisy.set_ones_of_16(15);
  CHECK(ones(noisy) > 14700);
  CHECK(ones(noisy) < 15300);
}

TEST_CASE("A DSK image becomes a readable flux disk", "[floppy]") {
  const auto disk = flux_from_cpc_dsk(make_dsk(3));
  CHECK(disk.cylinders() == 3);
  CHECK(disk.sides() == 1);
  WeakBitRng rng;
  const auto t2 = mfm_format::decode_sectors(*disk.track(2, 0), rng);
  REQUIRE(t2.size() == 9);
  CHECK(t2[4].r == 5);
  CHECK(t2[4].data == pattern(512, 2 * 16 + 4));
}

TEST_CASE("A blank EDSK (every track unformatted) is a 40-track disc, and a drive holding it is ready", "[floppy]") {
  std::vector<std::uint8_t> d(256, 0);
  const std::string magic = "EXTENDED CPC DSK File\r\nDisk-Info\r\n";
  std::copy(magic.begin(), magic.end(), d.begin());
  d[0x30] = 40;
  d[0x31] = 1;
  const auto disk = flux_from_cpc_dsk(d);
  CHECK(disk.cylinders() == 40);
  CHECK(disk.track(0, 0) == nullptr);
  Upd765Rig rig(disk);
  rig.command({0x04, 0x00});  // SENSE DRIVE STATUS
  const auto st3 = rig.result();
  REQUIRE(st3.size() == 1);
  CHECK((st3[0] & 0x20) == 0x20);  // ready
  rig.command({0x4A, 0x00});       // READ ID: no marks
  const auto id = rig.result();
  REQUIRE(id.size() == 7);
  CHECK((id[0] & 0xC8) == 0x40);   // abnormal, not Not Ready
  CHECK((id[1] & 0x01) == 0x01);   // Missing Address Mark
}

TEST_CASE("uPD765 seeks, reads IDs and reads sectors", "[floppy][upd765]") {
  Upd765Rig rig(flux_from_cpc_dsk(make_dsk(5)));
  rig.command({0x03, 0xAF, 0x03});  // SPECIFY
  rig.command({0x10});              // VERSION
  CHECK(rig.result() == std::vector<std::uint8_t>{0x80});
  rig.seek(3);
  CHECK(rig.drive.current_cylinder() == 3);

  rig.command({0x4A, 0x00});  // READ ID (MFM)
  const auto id = rig.result();
  REQUIRE(id.size() == 7);
  CHECK((id[0] & 0xC0) == 0);
  CHECK(id[3] == 3);
  CHECK(id[6] == 2);

  // READ DATA sectors 2..3
  rig.command({0x46, 0x00, 3, 0, 2, 2, 3, 0x2A, 0xFF});
  const auto bytes = rig.read_exec(1024);
  REQUIRE(bytes.size() == 1024);
  CHECK(std::equal(bytes.begin(), bytes.begin() + 512, pattern(512, 3 * 16 + 1).begin()));
  CHECK(std::equal(bytes.begin() + 512, bytes.end(), pattern(512, 3 * 16 + 2).begin()));
  const auto res = rig.result();
  REQUIRE(res.size() == 7);
  CHECK(res[0] == 0x40);  // abnormal termination
  CHECK(res[1] == 0x80);  // EN: ran to EOT
  CHECK(res[5] == 3);

  // A sector that isn't there: ND after two index holes.
  rig.command({0x46, 0x00, 3, 0, 0x33, 2, 0x33, 0x2A, 0xFF});
  const auto nd = rig.result();
  REQUIRE(nd.size() == 7);
  CHECK((nd[1] & 0x04) != 0);
}

TEST_CASE("uPD765 writes sectors that read back, and formats tracks", "[floppy][upd765]") {
  Upd765Rig rig(flux_from_cpc_dsk(make_dsk(2)));
  rig.seek(1);
  const auto payload = pattern(512, 99);
  rig.command({0x45, 0x00, 1, 0, 5, 2, 5, 0x2A, 0xFF});  // WRITE DATA sector 5
  for (const auto b : payload) {
    REQUIRE(rig.wait_rqm(false));
    rig.fdc.write_data(b);
  }
  const auto wr = rig.result();
  REQUIRE(wr.size() == 7);
  CHECK(wr[1] == 0x80);
  CHECK(rig.drive.disk->has_writes());

  rig.command({0x46, 0x00, 1, 0, 5, 2, 5, 0x2A, 0xFF});
  CHECK(rig.read_exec(512) == payload);
  (void)rig.result();

  // FORMAT 4 x 256-byte sectors &41-&44 filled with &AA
  rig.command({0x4D, 0x00, 1, 4, 0x2A, 0xAA});
  for (int s = 0; s < 4; ++s) {
    for (const std::uint8_t b : {std::uint8_t{1}, std::uint8_t{0}, static_cast<std::uint8_t>(0x41 + s), std::uint8_t{1}}) {
      REQUIRE(rig.wait_rqm(false));
      rig.fdc.write_data(b);
    }
  }
  (void)rig.result();
  WeakBitRng rng;
  const auto secs = mfm_format::decode_sectors(*rig.drive.disk->track(1, 0), rng);
  REQUIRE(secs.size() == 4);
  CHECK(secs[2].r == 0x43);
  CHECK(secs[2].data == std::vector<std::uint8_t>(256, 0xAA));
}

TEST_CASE("uPD765 state mid-read continues identically", "[floppy][upd765]") {
  const auto image = make_dsk(2);
  Upd765Rig a(flux_from_cpc_dsk(image));
  a.command({0x46, 0x00, 0, 0, 1, 2, 9, 0x2A, 0xFF});
  const auto first = a.read_exec(700);
  REQUIRE(first.size() == 700);

  std::vector<std::byte> state;
  {
    auto w = emu::StateArchive::writer(state);
    a.fdc.sync_state(w);
    a.drive.sync_state(w);
    a.drive.disk->sync_writes(w);
  }
  Upd765Rig b(flux_from_cpc_dsk(image));
  {
    auto r = emu::StateArchive::reader(state);
    b.fdc.sync_state(r);
    b.drive.sync_state(r);
    b.drive.disk->sync_writes(r);
  }
  const auto rest_a = a.read_exec(9 * 512 - 700);
  const auto rest_b = b.read_exec(9 * 512 - 700);
  CHECK(rest_a.size() == 9 * 512 - 700);
  CHECK(rest_a == rest_b);
  CHECK(a.result() == b.result());
}

TEST_CASE("WD1793 restores, seeks, reads and writes TR-DOS sectors", "[floppy][wd1793]") {
  std::vector<std::uint8_t> trd(80 * 2 * 16 * 256);
  for (std::size_t i = 0; i < trd.size(); ++i) {
    trd[i] = static_cast<std::uint8_t>(i / 256);
  }
  trd[8 * 256 + 0xE3] = 0x16;
  trd[8 * 256 + 0xE7] = 0x10;
  REQUIRE(is_trd(trd));

  FloppyDrive drive(FloppyDriveProfile::kFloppy35);
  drive.disk = std::make_shared<FluxDisk>(flux_from_trd(trd));
  Wd1793 fdc;
  fdc.drives[0] = &drive;
  fdc.configure_timing(3'500'000);
  auto run_until_idle = [&] {
    for (int i = 0; i < 3'500'000 && (fdc.read_status() & 0x01) != 0; ++i) {
      fdc.clock(16);
    }
  };
  fdc.set_system(0, 0, true);
  fdc.write_command(0x08);  // RESTORE
  run_until_idle();
  CHECK((fdc.read_status() & 0x04) != 0);  // track 0
  fdc.write_data(5);
  fdc.write_command(0x18);  // SEEK to 5
  run_until_idle();
  CHECK(drive.current_cylinder() == 5);
  CHECK(fdc.read_track() == 5);

  fdc.write_sector(3);
  fdc.write_command(0x80);  // READ SECTOR
  for (int i = 0; i < 1000 && !fdc.data_request(); ++i) {
    fdc.clock(16);
  }
  std::vector<std::uint8_t> got;
  while (fdc.data_request()) {
    got.push_back(fdc.read_data());
  }
  REQUIRE(got.size() == 256);
  // track 5 side 0 = logical sector (5 * 2 + 0) * 16 + 2
  CHECK(got[0] == static_cast<std::uint8_t>(5 * 32 + 2));

  fdc.write_sector(4);
  fdc.write_command(0xA0);  // WRITE SECTOR
  for (int i = 0; i < 256; ++i) {
    fdc.write_data(static_cast<std::uint8_t>(0xFF - i));
  }
  CHECK((fdc.read_status() & 0x01) == 0);
  fdc.write_command(0x80);
  for (int i = 0; i < 1000 && !fdc.data_request(); ++i) {
    fdc.clock(16);
  }
  got.clear();
  while (fdc.data_request()) {
    got.push_back(fdc.read_data());
  }
  REQUIRE(got.size() == 256);
  CHECK(got[10] == 0xFF - 10);
}

TEST_CASE("SCL images become TR-DOS disks", "[floppy]") {
  std::vector<std::uint8_t> scl{'S', 'I', 'N', 'C', 'L', 'A', 'I', 'R', 1};
  const std::uint8_t entry[14] = {'h', 'e', 'l', 'l', 'o', ' ', ' ', ' ', 'B', 0x10, 0x00, 0x00, 0x02, 2};
  scl.insert(scl.end(), std::begin(entry), std::end(entry));
  for (int i = 0; i < 512; ++i) {
    scl.push_back(static_cast<std::uint8_t>(i));
  }
  const auto trd = scl_to_trd(scl);
  CHECK(is_trd(trd));
  CHECK(trd[0] == 'h');
  CHECK(trd[15] == 1);                  // starts on track 1
  CHECK(trd[16 * 256 + 300] == 300 % 256);
  CHECK(trd[8 * 256 + 0xE4] == 1);      // one file
}

TEST_CASE("Real disk images in tests/data/local parse", "[floppy][local]") {
  const auto dir = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/disks";
  std::error_code ec;
  if (!std::filesystem::is_directory(dir, ec)) {
    SKIP("no local disks");
  }
  int n = 0;
  for (const auto& e : std::filesystem::recursive_directory_iterator(dir)) {
    // flux dumps are tens of megabytes of flux: flux_format_tests.cpp checks them, hidden
    if (!e.is_regular_file() || e.path().parent_path().filename() == "flux") {
      continue;
    }
    std::ifstream in(e.path(), std::ios::binary);
    const std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)), {});
    INFO(e.path().string());
    FluxDisk disk;
    REQUIRE_NOTHROW(disk = load_disk_image(bytes));
    CHECK(disk.cylinders() > 0);
    WeakBitRng rng;
    if (auto t = disk.track(0, 0)) {
      CHECK_FALSE(mfm_format::decode_sectors(*t, rng).empty());
    }
    ++n;
  }
  INFO(n << " disks");
  CHECK(n >= 0);
}

TEST_CASE("Disk writers: a DSK and a TRD come back from their flux as written (decision 20)", "[floppy]") {
  // the DSK's tracks, through flux and back to an EDSK, then flux again: the same sectors
  const auto disk = flux_from_cpc_dsk(make_dsk(4));
  const auto edsk = edsk_from_flux(disk);
  REQUIRE(is_cpc_dsk(edsk));
  const auto parsed = parse_cpc_dsk(edsk);
  CHECK(parsed.extended);
  CHECK(parsed.track_count == 4);
  REQUIRE(parsed.tracks.size() == 4);
  for (int t = 0; t < 4; ++t) {
    INFO(t);
    const auto& tr = parsed.tracks[static_cast<std::size_t>(t)];
    REQUIRE(tr.sectors.size() == 9);
    for (int s = 0; s < 9; ++s) {
      CHECK(tr.sectors[static_cast<std::size_t>(s)].r == 1 + s);
      CHECK(tr.sectors[static_cast<std::size_t>(s)].data == pattern(512, t * 16 + s));
    }
  }
  // a TRD: 80 cylinders, two sides, 16 x 256
  std::vector<std::uint8_t> trd(80 * 2 * 16 * 256);
  for (std::size_t i = 0; i < trd.size(); ++i) {
    trd[i] = static_cast<std::uint8_t>(i * 13 + (i >> 8));
  }
  trd[8 * 256 + 0xE3] = 0x16;  // the disk type: 80 tracks, double-sided
  CHECK(trd_from_flux(flux_from_trd(trd)) == trd);
}

TEST_CASE("Disk writers: an EDSK keeps the sectors with no data after their ID", "[floppy]") {
  std::vector<TrackSector> sectors;
  for (int n = 0; n < 9; ++n) {
    TrackSector s;
    s.r = static_cast<std::uint8_t>(n + 1);
    s.n = 2;
    s.data = pattern(512, n);
    s.no_data = n == 0 || n == 4 || n == 5 || n == 8; // the first, two together and the last
    s.id_crc_error = n == 5;
    sectors.push_back(std::move(s));
  }
  FluxDisk disk;
  disk.set_track(0, 0, mfm_format::build_standard_track(sectors, 54));
  disk.declare_geometry(1, 1);
  const auto edsk = edsk_from_flux(disk);
  const auto parsed = parse_cpc_dsk(edsk);
  REQUIRE(parsed.tracks.size() == 1);
  const auto& read = parsed.tracks[0].sectors;
  REQUIRE(read.size() == 9);
  for (std::size_t n = 0; n < 9; ++n) {
    INFO(n);
    CHECK(read[n].r == n + 1);
    CHECK(read[n].no_data == sectors[n].no_data);
    CHECK(read[n].id_crc_error == sectors[n].id_crc_error);
    CHECK((read[n].no_data || read[n].data == sectors[n].data));
  }
  CHECK(edsk_from_flux(flux_from_cpc_dsk(edsk)) == edsk); // and so again
}

TEST_CASE("Disk writers: a written disk goes back in its own format, else the machine's", "[floppy]") {
  std::vector<std::uint8_t> trd(80 * 2 * 16 * 256, 0x11);
  trd[8 * 256 + 0xE3] = 0x16;
  const auto disk = flux_from_trd(trd);
  CHECK(write_disk_image(disk, "game.trd", "dsk")->extension == "trd");
  CHECK(write_disk_image(disk, "game.TRD", "dsk")->extension == "trd");
  CHECK(write_disk_image(disk, "game.scl", "trd")->extension == "trd");  // (an SCL is written as the TRD it is)
  CHECK(write_disk_image(disk, "game.ipf", "dsk")->extension == "dsk");  // not writable in kind: the machine's
  CHECK(write_disk_image(disk, "game.dsk", "trd")->extension == "dsk");
  // a BBC Micro's disc, two sides: the SSD and the FSD it came from can't hold the second, a DSD does
  const auto dfs = load_acorn_disc("game.dsd", std::vector<std::uint8_t>(80 * 2 * 10 * 256, 0x5A));
  CHECK(write_disk_image(dfs, "game.dsd", "ssd")->extension == "dsd");
  CHECK(write_disk_image(dfs, "game.ssd", "ssd")->extension == "dsd");
  CHECK(write_disk_image(dfs, "game.fsd", "ssd")->extension == "dsd");
  CHECK_FALSE(write_disk_image(disk, "game.ipf", "").has_value());
}

// The Opus Discovery's OPD: one side (180K) or two (360K), the first side's tracks then the second's, 18 sectors of
// 256 bytes numbered from 0; read into flux and written back, every byte the same; a write-back named .opd is one.
TEST_CASE("OPD images read and write back", "[floppy][opd]") {
  for (const int sides : {1, 2}) {
    std::vector<std::uint8_t> image(static_cast<std::size_t>(sides) * 40 * 18 * 256);
    for (std::size_t i = 0; i < image.size(); ++i) {
      image[i] = static_cast<std::uint8_t>(i * 7 + i / 256);
    }
    REQUIRE(vitrine::devices::is_opd_size(image));
    const auto disk = vitrine::devices::flux_from_opd(image);
    CHECK(disk.sides() == sides);
    CHECK(vitrine::devices::opd_from_flux(disk) == image);
    const auto written = vitrine::devices::write_disk_image(disk, "x.opd", "dsk");
    REQUIRE(written.has_value());
    CHECK(written->extension == "opd");
    CHECK(written->image == image);
  }
  CHECK(!vitrine::devices::is_opd_size(std::vector<std::uint8_t>(1000)));
}

TEST_CASE("A disk with something its sector image can't hold is saved another way", "[floppy][formats]") {
  using namespace vitrine::devices;
  const std::vector<std::uint8_t> trd(80 * 2 * 16 * 256, 0x33);
  const auto with_change = [&](auto change) {
    auto disk = flux_from_trd(trd);
    WeakBitRng rng;
    auto sectors = mfm_format::to_track_sectors(*disk.track(5, 1), rng);
    change(sectors);
    disk.set_track(5, 1, mfm_format::build_standard_track(sectors, 20));
    return disk;
  };
  const auto plain = write_disk_image(with_change([](auto& s) { s[3].data.assign(256, 0x77); }), "game.trd", "trd");
  CHECK(plain->extension == "trd");
  CHECK_FALSE(plain->converted);
  CHECK(plain->note.empty());
  CHECK(plain->image[(5 * 2 + 1) * 16 * 256 + 3 * 256] == 0x77);

  const auto crc = with_change([](auto& s) { s[3].data_crc_error = true; });
  const auto deleted = with_change([](auto& s) { s[3].deleted = true; });
  const auto missing = with_change([](auto& s) { s.erase(s.begin() + 3); });
  const auto odd = with_change([](auto& s) { s[3].r = 0xF5; });
  for (const auto* disk : {&crc, &deleted, &missing, &odd}) {
    const auto written = write_disk_image(*disk, "game.trd", "trd");
    CHECK(written->extension == "dsk");
    CHECK(written->converted);
    CHECK_FALSE(written->note.empty());
    CHECK(holds_the_disk(load_disk_image(written->image), *disk));
  }

  // single density has no other format to go to: it isn't saved, and says so
  auto dfs = load_acorn_disc("a.ssd", std::vector<std::uint8_t>(40 * 10 * 256, 0x11));
  WeakBitRng rng;
  auto located = fm_format::decode_sectors(*dfs.track(2, 0), rng);
  std::vector<TrackSector> sectors;
  for (const auto& s : located) {
    sectors.push_back({.c = s.c, .h = s.h, .r = s.r, .n = s.n, .data = s.data, .data_crc_error = s.r == 4});
  }
  dfs.set_track(2, 0, fm_format::build_standard_track(sectors));
  const auto refused = write_disk_image(dfs, "a.ssd", "ssd");
  CHECK(refused->image.empty());
  CHECK_FALSE(refused->note.empty());
}

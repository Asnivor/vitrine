// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// Derived from: BizHawk (not upstream) src/BizHawk.Tests.Emulation.Cores/Floppy/Upd765CommandSetTests.cs
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

// The uPD765's READ A TRACK and the three SCANs, after the NEC datasheet (Table 4 for the scan
// conditions): READ A TRACK reads whole sectors in physical order, runs past a data field with a
// larger N (the CPC protections that read the CRC and gap), reports a mismatched ID without
// stopping, overruns when the host stops reading and not when it reads slowly; the scans report
// SH/SN as the table says and walk on to later sectors.

#include "devices/storage/floppy/controllers/upd765/upd765.h"
#include "devices/storage/floppy/media/flux_disk.h"
#include "devices/storage/floppy/media/mfm_format.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <memory>
#include <vector>

using namespace vitrine;
using namespace vitrine::devices;

namespace {

constexpr std::uint8_t kRqm = 0x80;
constexpr std::uint8_t kSt1Nd = 0x04, kSt1En = 0x80;
constexpr std::uint8_t kSt2Sn = 0x04, kSt2Sh = 0x08;
constexpr std::uint8_t kReadTrack = 0x42;  // MF set
constexpr std::uint8_t kScanEqual = 0x51, kScanLow = 0x59, kScanHigh = 0x5D;

std::vector<std::uint8_t> fill(int n, std::uint8_t v) { return std::vector<std::uint8_t>(static_cast<std::size_t>(n), v); }

// A CPC-style track: nine 512-byte sectors numbered from &41, each filled with its own value.
struct Rig {
  FloppyDrive drive;
  Upd765 fdc;

  explicit Rig(bool formatted = true) {
    auto disk = std::make_shared<FluxDisk>();
    if (formatted) {
      std::vector<TrackSector> secs;
      for (int i = 0; i < 9; ++i) {
        TrackSector s;
        s.c = 0, s.h = 0, s.r = static_cast<std::uint8_t>(0x41 + i), s.n = 2;
        s.data = fill(512, static_cast<std::uint8_t>(0x10 + i));
        secs.push_back(std::move(s));
      }
      disk->set_track(0, 0, mfm_format::build_standard_track(secs));
    } else {
      disk->set_track(0, 0, nullptr);
    }
    drive.disk = disk;
    drive.motor_on = true;
    fdc.drives[0] = &drive;
    fdc.configure_timing(4'000'000);
    fdc.reset();
  }

  void send(std::initializer_list<std::uint8_t> bytes) {
    for (const auto b : bytes) {
      fdc.write_data(b);
    }
  }

  void wait_rqm() {
    int guard = 0;
    while ((fdc.read_status() & kRqm) == 0) {
      fdc.clock(64);
      REQUIRE(++guard < 1'000'000);
    }
  }

  std::vector<std::uint8_t> read_exec(int count) {
    std::vector<std::uint8_t> out;
    for (int i = 0; i < count; ++i) {
      wait_rqm();
      out.push_back(fdc.read_data());
    }
    return out;
  }

  std::vector<std::uint8_t> result() { return read_exec(7); }

  void write_exec(const std::vector<std::uint8_t>& data) {
    for (const auto b : data) {
      wait_rqm();
      fdc.write_data(b);
    }
  }
};

} // namespace

TEST_CASE("uPD765 READ A TRACK returns sectors in physical order", "[floppy][upd765]") {
  Rig rig;
  rig.send({kReadTrack, 0x00, 0, 0, 0x41, 2, 3, 0x2A, 0xFF});  // unit/head, C, H, R, N, EOT, GPL, DTL
  const auto data = rig.read_exec(3 * 512);
  CHECK(data[0] == 0x10);
  CHECK(data[512] == 0x11);
  CHECK(data[1024] == 0x12);
  const auto r = rig.result();
  CHECK((r[0] & 0xC0) == 0x40);  // ends at EOT with EN: abnormal without Terminal Count, as on a CPC
  CHECK((r[1] & kSt1En) == kSt1En);
}

TEST_CASE("uPD765 READ A TRACK overruns when the host stops reading", "[floppy][upd765]") {
  // as Space Racer's Loriciel check: N = 3, the first 519 bytes, then a status poll until it ends
  Rig rig;
  rig.send({kReadTrack, 0x00, 0, 0, 0x41, 3, 0x41, 0x2A, 0xFF});
  rig.read_exec(0x207);
  int guard = 0;
  while ((rig.fdc.read_status() & 0x20) != 0) {
    rig.fdc.clock(40);
    REQUIRE(++guard < 100'000);
  }
  const auto r = rig.result();
  CHECK((r[0] & 0xC0) == 0x40);
  CHECK((r[1] & 0x10) == 0x10);  // OR
}

TEST_CASE("uPD765 READ A TRACK does not overrun a slow, steady host", "[floppy][upd765]") {
  Rig rig;
  rig.send({kReadTrack, 0x00, 0, 0, 0x41, 2, 1, 0x2A, 0xFF});
  rig.read_exec(1);  // waits out the index and the first sector
  for (int i = 1; i < 512; ++i) {
    rig.fdc.clock(200);  // 50 us at 4 MHz between bytes
    INFO("byte " << i);
    REQUIRE((rig.fdc.read_status() & kRqm) != 0);
    rig.fdc.read_data();
  }
  const auto r = rig.result();
  CHECK((r[1] & 0x10) == 0);
}

TEST_CASE("uPD765 READ A TRACK with a larger N reads past the data field into the gap", "[floppy][upd765]") {
  Rig rig;
  rig.send({kReadTrack, 0x00, 0, 0, 0x41, 3, 1, 0x2A, 0xFF});  // 1024 bytes from 512-byte sectors
  const auto data = rig.read_exec(1024);
  for (int i = 0; i < 512; ++i) {
    REQUIRE(data[static_cast<std::size_t>(i)] == 0x10);
  }
  bool spilled = false;
  for (int i = 512; i < 1024 && !spilled; ++i) {
    spilled = data[static_cast<std::size_t>(i)] != 0x10;
  }
  CHECK(spilled);  // the CRC and the gap, not more sector data
}

TEST_CASE("uPD765 READ A TRACK reports a mismatched ID without stopping", "[floppy][upd765]") {
  Rig rig;
  rig.send({kReadTrack, 0x00, 0, 0, 0x99, 2, 2, 0x2A, 0xFF});
  const auto data = rig.read_exec(2 * 512);
  CHECK(data[0] == 0x10);
  const auto r = rig.result();
  CHECK((r[1] & kSt1Nd) != 0);
}

TEST_CASE("uPD765 READ A TRACK stopped by TC ends normally and still reports a damaged sector", "[floppy][upd765]") {
  Rig rig;
  auto disk = std::make_shared<FluxDisk>();
  std::vector<TrackSector> sectors(2);
  for (int i = 0; i < 2; ++i) {
    TrackSector& sector = sectors[static_cast<std::size_t>(i)];
    sector.r = static_cast<std::uint8_t>(1 + i);
    sector.n = 2;
    sector.data = fill(512, static_cast<std::uint8_t>(0x20 + i));
  }
  sectors[0].data_crc_error = true;
  disk->set_track(0, 0, mfm_format::build_standard_track(sectors));
  rig.drive.disk = disk;
  rig.send({kReadTrack, 0x00, 0, 0, 1, 2, 2, 0x2A, 0xFF});
  (void)rig.read_exec(2 * 512);
  rig.fdc.terminal_count();
  const auto result = rig.result();
  CHECK((result[0] & 0xC0) == 0);
  CHECK((result[1] & kSt1En) == 0);
  CHECK((result[1] & 0x20) != 0);  // DE
}

TEST_CASE("uPD765 READ DATA stopped by TC knows nothing of a damaged sector after it", "[floppy][upd765]") {
  Rig rig;
  auto disk = std::make_shared<FluxDisk>();
  std::vector<TrackSector> sectors(2);
  for (int i = 0; i < 2; ++i) {
    TrackSector& sector = sectors[static_cast<std::size_t>(i)];
    sector.r = static_cast<std::uint8_t>(1 + i);
    sector.n = 2;
    sector.data = fill(512, static_cast<std::uint8_t>(0x20 + i));
  }
  sectors[1].data_crc_error = true;
  disk->set_track(0, 0, mfm_format::build_standard_track(sectors));
  rig.drive.disk = disk;
  rig.send({0x46, 0x00, 0, 0, 1, 2, 9, 0x2A, 0xFF});
  (void)rig.read_exec(512);
  rig.fdc.terminal_count();
  const auto result = rig.result();
  CHECK((result[0] & 0xC0) == 0);
  CHECK(result[1] == 0);
  CHECK(result[2] == 0);
  CHECK(result[5] == 2);
}

TEST_CASE("uPD765 READ DATA finds a sector inside another's data field where the wiring says so", "[floppy][upd765]") {
  // Sector 1 has 512 bytes, and sector 2, of 128, lies whole within them.
  MfmTrackWriter writer;
  const auto id = [&](std::uint8_t r, std::uint8_t n) {
    writer.write_bytes(0x00, 12);
    for (int i = 0; i < 3; ++i) {
      writer.write_sync_a1();
    }
    const std::uint16_t crc = mfm_format::id_field_crc(0, 0, r, n);
    for (const std::uint8_t byte : {std::uint8_t{0xFE}, std::uint8_t{0}, std::uint8_t{0}, r, n,
                                    static_cast<std::uint8_t>(crc >> 8), static_cast<std::uint8_t>(crc)}) {
      writer.write_byte(byte);
    }
    writer.write_bytes(0x4E, 22);
    writer.write_bytes(0x00, 12);
    for (int i = 0; i < 3; ++i) {
      writer.write_sync_a1();
    }
    writer.write_byte(0xFB);
  };
  writer.write_bytes(0x4E, 80);
  id(1, 2);
  writer.write_bytes(0x11, 100);
  id(2, 0);
  const std::vector<std::uint8_t> inner = fill(128, 0x77);
  writer.write_bytes(inner);
  std::uint16_t crc = 0xE295;  // after the three marks and FBh
  for (const std::uint8_t byte : inner) {
    crc = static_cast<std::uint16_t>(crc ^ (byte << 8));
    for (int bit = 0; bit < 8; ++bit) {
      crc = static_cast<std::uint16_t>((crc & 0x8000) != 0 ? (crc << 1) ^ 0x1021 : crc << 1);
    }
  }
  writer.write_byte(static_cast<std::uint8_t>(crc >> 8));
  writer.write_byte(static_cast<std::uint8_t>(crc));
  writer.write_bytes(0x4E, 5000);
  auto disk = std::make_shared<FluxDisk>();
  disk->set_track(0, 0, writer.build());

  Rig rig;
  rig.drive.disk = disk;
  rig.fdc.nested_ids = true;
  rig.send({0x46, 0x00, 0, 0, 2, 0, 2, 0x2A, 0x80});
  CHECK(rig.read_exec(128) == inner);
  CHECK((rig.result()[1] & 0x20) == 0);

  rig.fdc.nested_ids = false;
  rig.send({0x46, 0x00, 0, 0, 2, 0, 2, 0x2A, 0x80});
  CHECK((rig.result()[1] & kSt1Nd) != 0);
}

TEST_CASE("uPD765 READ A TRACK on an unformatted track reports a missing address mark", "[floppy][upd765]") {
  Rig rig(false);
  rig.send({kReadTrack, 0x00, 0, 0, 0x41, 2, 1, 0x2A, 0xFF});
  const auto r = rig.result();
  CHECK((r[0] & 0x40) != 0);
  CHECK((r[1] & 0x01) != 0);  // MA
}

TEST_CASE("uPD765: a track of the other density has no address mark (MA); one without the sector has no data (ND)",
          "[floppy][upd765]") {
  constexpr std::uint8_t kSt1Ma = 0x01;
  Rig rig;
  constexpr std::uint8_t kReadFm = 0x06, kReadMfm = 0x46, kWriteFm = 0x05;
  for (const std::uint8_t command : {kReadFm, kWriteFm}) {
    rig.send({command, 0x00, 0, 0, 0x41, 2, 0x41, 0x2A, 0xFF});
    CHECK((rig.result()[1] & (kSt1Ma | kSt1Nd)) == kSt1Ma);
  }
  rig.send({kReadMfm, 0x00, 0, 0, 0x7F, 2, 0x7F, 0x2A, 0xFF});
  CHECK((rig.result()[1] & (kSt1Ma | kSt1Nd)) == kSt1Nd);
}

TEST_CASE("uPD765 FORMAT leaves the gap it is asked for, where the machine uses it", "[floppy][upd765]") {
  for (const bool uses_gap : {false, true}) {
    INFO(uses_gap);
    Rig rig;
    rig.fdc.uses_format_gap = uses_gap;
    rig.send({0x4D, 0x00, 1, 16, 0x36, 0xE5}); // sixteen sectors of 256 bytes, GPL 36h
    std::vector<std::uint8_t> ids;
    for (int r = 1; r <= 16; ++r) {
      ids.insert(ids.end(), {0, 0, static_cast<std::uint8_t>(r), 1});
    }
    rig.write_exec(ids);
    CHECK((rig.result()[0] & 0xC0) == 0);
    WeakBitRng rng;
    const auto track = rig.drive.disk->track(0, 0);
    CHECK(track->cell_count() <= 100'000);
    CHECK((mfm_format::decode_sectors(*track, rng).size() == 16) == uses_gap);
    if (uses_gap) {
      rig.send({0x45, 0x00, 0, 0, 1, 1, 1, 0x0E, 0xFF}); // write sector 1
      rig.write_exec(fill(256, 0x5A));
      const auto written = rig.drive.disk->track(0, 0);
      CHECK(written->cell_count() <= 100'000);
      const auto sectors = mfm_format::decode_sectors(*written, rng);
      REQUIRE(sectors.size() == 16);
      CHECK(sectors[0].data == fill(256, 0x5A));
      CHECK(sectors[15].data == fill(256, 0xE5));
    }
  }
}

TEST_CASE("uPD765 SCAN EQUAL sets SH on a match", "[floppy][upd765]") {
  Rig rig;
  rig.send({kScanEqual, 0x00, 0, 0, 0x41, 2, 0x41, 0x2A, 1});  // unit/head, C, H, R, N, EOT, GPL, STP
  rig.write_exec(fill(512, 0x10));
  const auto r = rig.result();
  CHECK((r[2] & kSt2Sh) != 0);
  CHECK((r[2] & kSt2Sn) == 0);
}

TEST_CASE("uPD765 SCAN EQUAL sets SN when nothing matches, and ends normally", "[floppy][upd765]") {
  Rig rig;
  rig.send({kScanEqual, 0x00, 0, 0, 0x41, 2, 0x41, 0x2A, 1});
  rig.write_exec(fill(512, 0x99));
  const auto r = rig.result();
  CHECK((r[2] & kSt2Sn) != 0);
  CHECK((r[2] & kSt2Sh) == 0);
  CHECK((r[1] & kSt1En) == 0);  // a scan reports no EN (Kevin Thacker's fdctest3 on a 6128)
  CHECK((r[0] & 0xC0) == 0);
}

TEST_CASE("uPD765 SCAN LOW OR EQUAL satisfied but unequal reports neither bit", "[floppy][upd765]") {
  Rig rig;
  rig.send({kScanLow, 0x00, 0, 0, 0x41, 2, 0x41, 0x2A, 1});
  rig.write_exec(fill(512, 0x20));  // the disk's &10 is lower
  const auto r = rig.result();
  CHECK((r[2] & kSt2Sh) == 0);
  CHECK((r[2] & kSt2Sn) == 0);
}

TEST_CASE("uPD765 SCAN HIGH OR EQUAL rejects lower disk data", "[floppy][upd765]") {
  Rig rig;
  rig.send({kScanHigh, 0x00, 0, 0, 0x41, 2, 0x41, 0x2A, 1});
  rig.write_exec(fill(512, 0x20));
  const auto r = rig.result();
  CHECK((r[2] & kSt2Sn) != 0);
}

TEST_CASE("uPD765 a scan walks on to later sectors and reports where it hit", "[floppy][upd765]") {
  Rig rig;
  rig.send({kScanEqual, 0x00, 0, 0, 0x41, 2, 0x43, 0x2A, 1});  // &41..&43 for the third sector's bytes
  rig.write_exec(fill(512, 0x12));
  rig.write_exec(fill(512, 0x12));
  rig.write_exec(fill(512, 0x12));
  const auto r = rig.result();
  CHECK((r[2] & kSt2Sh) != 0);
  CHECK(r[5] == 0x43);
}

TEST_CASE("uPD765: with READY tied and no disk a read waits for one", "[floppy][upd765]") {
  Rig rig;
  rig.fdc.ready_tied = true;
  rig.fdc.waits_for_disk = true;
  const auto disk = rig.drive.disk;
  rig.drive.disk = nullptr;
  rig.send({0x46, 0x00, 0, 0, 0x41, 2, 0x41, 0x2A, 0xFF});
  for (int i = 0; i < 4000; ++i) {
    rig.fdc.clock(4000); // four seconds
  }
  CHECK((rig.fdc.read_status() & 0x90) == 0x10); // still at it
  SECTION("a reset ends it") {
    rig.fdc.reset();
    CHECK((rig.fdc.read_status() & 0x90) == 0x80);
  }
  SECTION("or a disk, and then the sector is read") {
    rig.drive.disk = disk;
    CHECK(rig.read_exec(512) == fill(512, 0x10));
    CHECK((rig.result()[2] & 0x7F) == 0);
  }
}

TEST_CASE("uPD765: an IBM PC's reset gives one interrupt for its four ready changes", "[devices][floppy]") {
  struct Line final : FdcHost {
    void on_fdc_interrupt(bool level) override { rises += level ? 1 : 0; }
    int rises = 0;
  };
  for (const bool shared : {false, true}) {
    Rig rig;
    Line line;
    rig.fdc.host = &line;
    rig.fdc.ready_all_units = true;
    rig.fdc.ready_changes_share_irq = shared;
    rig.fdc.reset();
    rig.fdc.clock(8000);
    CHECK(line.rises == 1);
    rig.fdc.write_data(0x08); // SENSE INTERRUPT STATUS
    CHECK(rig.fdc.read_data() == 0xC0);
    (void)rig.fdc.read_data();
    rig.fdc.clock(8000);
    CHECK(line.rises == (shared ? 1 : 2));
    rig.fdc.write_data(0x08); // the other units' changes are still there to be read
    CHECK(rig.fdc.read_data() == 0xC1);
  }
}

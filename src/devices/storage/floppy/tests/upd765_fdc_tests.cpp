// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// Derived from: BizHawk (not upstream) src/BizHawk.Tests.Emulation.Cores/Floppy/Upd765FdcTests.cs
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

// The uPD765 through its registers, with its timing: the MSR through a read (Kevin Thacker's fdc_read),
// No Data and Missing Address Mark (not Not Ready on a ready drive), Read ID, a timed seek reported
// through Sense Interrupt with the interrupt line (fdc_gen's busy bit), Sense Drive, the drive's
// spin-up and index pulse, Read Deleted Data and the Control Mark, Write Data and its refusal on a
// protected disk, Format, and the EME-150's step floor and settle (fdc_seek on a 6128).

#include "devices/storage/floppy/controllers/upd765/upd765.h"
#include "devices/storage/floppy/media/flux_disk.h"
#include "devices/storage/floppy/media/mfm_format.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <vector>

using namespace vitrine;
using namespace vitrine::devices;

namespace {

constexpr std::uint8_t kCb = 0x10, kExm = 0x20, kDio = 0x40, kRqm = 0x80;
constexpr std::uint8_t kSt0Abnormal = 0x40, kSt0Se = 0x20, kSt0Nr = 0x08;
constexpr std::uint8_t kSt1Ma = 0x01, kSt1Nw = 0x02, kSt1Nd = 0x04, kSt1En = 0x80;
constexpr std::uint8_t kSt3T0 = 0x10, kSt3Ry = 0x20;
constexpr int kHz = 3'546'900;

std::vector<std::uint8_t> fill(int n, std::uint8_t v) { return std::vector<std::uint8_t>(static_cast<std::size_t>(n), v); }

TrackSector sector(std::uint8_t r, std::uint8_t v, bool deleted = false) {
  TrackSector s;
  s.r = r, s.n = 2, s.data = fill(512, v), s.deleted = deleted;
  return s;
}

struct Host : FdcHost {
  bool line = false;
  int edges = 0;
  void on_fdc_interrupt(bool asserted) override {
    line = asserted;
    ++edges;
  }
};

struct Rig {
  FloppyDrive drive;
  Upd765 fdc;

  // a track of two sectors: R1 of &11, R2 of &22 (or `sectors`); no disk at all with `no_disk`
  explicit Rig(std::vector<TrackSector> sectors = {sector(1, 0x11), sector(2, 0x22)}, bool protect = false,
               bool no_disk = false, FloppyDriveProfile profile = FloppyDriveProfile::kGeneric)
      : drive(profile) {
    if (!no_disk) {
      auto disk = std::make_shared<FluxDisk>();
      disk->set_track(0, 0, mfm_format::build_standard_track(sectors));
      disk->write_protected = protect;
      drive.disk = disk;
    }
    drive.motor_on = true;
    fdc.drives[0] = &drive;
    fdc.configure_timing(kHz);
    fdc.reset();
    // Vitrine: a drive ready at reset is reported by polling (ST0 &C0); taken here, so each test
    // starts with nothing pending
    fdc.clock(1);
    if (fdc.int_pending()) {
      send({0x08});
      (void)fdc.read_data();
      (void)fdc.read_data();
    }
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
  void write_exec(const std::vector<std::uint8_t>& data) {
    for (const auto b : data) {
      wait_rqm();
      fdc.write_data(b);
    }
  }
  // past the CRC tail (or a search) to the result phase, then its seven bytes
  std::vector<std::uint8_t> result() {
    int guard = 0;
    while ((fdc.read_status() & (kRqm | kDio | kExm)) != (kRqm | kDio)) {
      fdc.clock(64);
      REQUIRE(++guard < 1'000'000);
    }
    std::vector<std::uint8_t> r;
    for (int i = 0; i < 7; ++i) {
      r.push_back(fdc.read_data());
    }
    return r;
  }
};

} // namespace

TEST_CASE("uPD765 Read Data: busy while searching, the bytes on demand, then the result", "[floppy][upd765]") {
  Rig rig;
  rig.send({0x46, 0x00, 0, 0, 1, 2, 1, 0x2A, 0xFF});
  CHECK(rig.fdc.read_status() == kCb);  // searching: CB only (fdc_read: &10)
  int guard = 0;
  while ((rig.fdc.read_status() & kRqm) == 0) {
    rig.fdc.clock(64);
    REQUIRE(++guard < 1'000'000);
  }
  const auto st = rig.fdc.read_status();
  CHECK((st & kExm) != 0);
  CHECK((st & kDio) != 0);
  CHECK((st & kCb) != 0);
  const auto data = rig.read_exec(512);
  for (const auto b : data) {
    REQUIRE(b == 0x11);
  }
  const auto r = rig.result();
  CHECK((r[1] & kSt1En) == kSt1En);
  CHECK((r[0] & 0xC0) == kSt0Abnormal);  // EN without Terminal Count
  CHECK(r[5] == 1);
  CHECK((rig.fdc.read_status() & kCb) == 0);
}

TEST_CASE("uPD765 in DMA mode with /DACK held off moves no bytes and ends Data Error (fdc_read \"msr bit 5\", a 6128)",
          "[floppy][upd765]") {
  Rig rig;
  rig.send({0x03, 0xAF, 0x02});  // SPECIFY, ND = 0: DMA
  rig.send({0x46, 0x00, 0, 0, 1, 2, 1, 0x2A, 0xFF});
  int guard = 0;
  while ((rig.fdc.read_status() & (kRqm | kDio | kExm)) != (kRqm | kDio)) {
    CHECK((rig.fdc.read_status() & (kExm | kRqm)) == 0);  // never a byte for the CPU, nor NDM
    rig.fdc.clock(64);
    REQUIRE(++guard < 1'000'000);
  }
  std::vector<std::uint8_t> r;
  for (int i = 0; i < 7; ++i) {
    r.push_back(rig.fdc.read_data());
  }
  CHECK((r[0] & 0xC0) == kSt0Abnormal);
  CHECK(r[1] == 0x20);  // Data Error
  CHECK(r[2] == 0x20);  // in the data field
  CHECK(r[5] == 1);     // the sector wasn't read through
  // (On a CPC every read after DMA mode has been on errors, even once it is off again, the suites' readme
  // says, cause unknown: not modelled.)
}

TEST_CASE("uPD765 Read Data of a missing sector reports No Data", "[floppy][upd765]") {
  Rig rig;
  rig.send({0x46, 0x00, 0, 0, 9, 2, 9, 0x2A, 0xFF});
  CHECK((rig.fdc.read_status() & kExm) == 0);
  const auto r = rig.result();
  CHECK((r[1] & kSt1Nd) == kSt1Nd);
  CHECK((r[0] & 0xC0) == kSt0Abnormal);
}

TEST_CASE("uPD765 Read ID returns a real sector's CHRN", "[floppy][upd765]") {
  Rig rig;
  rig.send({0x4A, 0x00});
  const auto first = rig.fdc.read_status();
  CHECK((first == kCb || first == (kCb | kExm)));  // loading the head, then EXM while it looks
  const auto r = rig.result();
  CHECK((r[5] == 1 || r[5] == 2));
  CHECK(r[6] == 2);
}

TEST_CASE("uPD765 Read ID on a ready drive with no marks is Missing Address Mark, not Not Ready",
          "[floppy][upd765]") {
  Rig rig;
  rig.drive.disk->set_track(0, 0, std::make_shared<MfmTrack>(std::vector<std::uint8_t>(2000), 16000));  // no sync
  rig.send({0x4A, 0x00});
  const auto r = rig.result();
  CHECK((r[0] & 0xC0) == kSt0Abnormal);
  CHECK((r[0] & kSt0Nr) == 0);
  CHECK((r[1] & kSt1Ma) == kSt1Ma);
}

TEST_CASE("uPD765 Read ID with no disk reports Not Ready", "[floppy][upd765]") {
  Rig rig({}, false, true);
  rig.send({0x4A, 0x00});
  const auto r = rig.result();
  CHECK((r[0] & kSt0Nr) == kSt0Nr);
}

TEST_CASE("uPD765 a seek is timed and reported through Sense Interrupt, with the interrupt line",
          "[floppy][upd765]") {
  Rig rig;
  Host host;
  rig.fdc.host = &host;
  rig.send({0x0F, 0x00, 0x05});
  CHECK_FALSE(rig.fdc.int_pending());
  CHECK((rig.fdc.read_status() & 0x01) != 0);  // drive 0 busy
  rig.fdc.clock(2'000'000);
  CHECK(rig.fdc.int_pending());
  CHECK(host.line);
  CHECK((rig.fdc.read_status() & 0x0F) == 0x01);  // busy until sensed (fdc_gen, 6128)
  rig.send({0x08});
  const auto st0 = rig.fdc.read_data();
  const auto pcn = rig.fdc.read_data();
  CHECK((rig.fdc.read_status() & 0x0F) == 0);
  CHECK((st0 & kSt0Se) == kSt0Se);
  CHECK(pcn == 5);
  CHECK_FALSE(rig.fdc.int_pending());
  CHECK_FALSE(host.line);
  rig.send({0x08});  // nothing pending
  CHECK(rig.fdc.read_data() == 0x80);
}

TEST_CASE("uPD765 Sense Interrupt does not raise the interrupt it is acknowledging", "[floppy][upd765]") {
  Rig rig;
  Host host;
  rig.fdc.host = &host;
  rig.send({0x08});  // nothing pending
  CHECK(rig.fdc.read_data() == 0x80);  // IC = 10: invalid, no interrupt
  CHECK_FALSE(rig.fdc.int_pending());
  CHECK_FALSE(host.line);
  // (A host that has the FDC's interrupt on INT, as the Amstrad PCW9512's CP/M does, would otherwise be
  // interrupted by the very command it uses to check for an interrupt, and could never leave its loop.)
}

// Vitrine: polling (Kevin Thacker's fdc_gen, "motor on (wait), sense int, motor off (wait), sense int"
// on the +3: &C0 then &C8, each with the PCN)
TEST_CASE("uPD765 polls the drives: a ready change raises an interrupt that Sense Interrupt reports",
          "[floppy][upd765]") {
  Rig rig;
  Host host;
  rig.fdc.host = &host;
  rig.drive.motor_on = false;
  rig.fdc.clock(64);
  CHECK(rig.fdc.int_pending());
  CHECK(host.line);
  CHECK((rig.fdc.read_status() & 0x0F) == 0);  // no busy bit: nothing was sought
  rig.send({0x08});
  CHECK(rig.fdc.read_data() == 0xC8);  // IC = 11 (ready changed), NR: unit 0 went not ready
  CHECK(rig.fdc.read_data() == 0);     // the PCN
  rig.fdc.clock(64);
  CHECK_FALSE(rig.fdc.int_pending());
  rig.send({0x08});
  CHECK(rig.fdc.read_data() == 0x80);  // nothing more
  rig.drive.motor_on = true;
  rig.fdc.clock(64);
  CHECK(rig.fdc.int_pending());
  rig.send({0x08});
  CHECK(rig.fdc.read_data() == 0xC0);  // ready again
  (void)rig.fdc.read_data();
  // while a command runs the lines are not polled: a change then is reported once it ends
  rig.send({0x04});  // Sense Drive Status: command phase, waiting for its parameter
  rig.drive.motor_on = false;
  rig.fdc.clock(64);
  CHECK_FALSE(rig.fdc.int_pending());
  rig.send({0x00});
  (void)rig.fdc.read_data();  // ST3
  rig.fdc.clock(64);
  CHECK(rig.fdc.int_pending());
  rig.send({0x08});
  CHECK(rig.fdc.read_data() == 0xC8);
}

// Vitrine: READY tied high (the Didaktik 80's MDOS 2 board, whose WD37C65B doesn't connect it): an empty drive
// with its motor off still seeks and reports ready and track 0, its ready never changes, and a read reports NR.
TEST_CASE("uPD765 with READY tied high seeks an empty drive", "[floppy][upd765]") {
  FloppyDrive drive(FloppyDriveProfile::kFloppy35);
  Upd765 fdc;
  fdc.ready_tied = true;
  fdc.drives[0] = &drive;
  fdc.configure_timing(kHz);
  fdc.reset();
  fdc.clock(64);
  fdc.write_data(0x08);  // the reset's ready change for unit 0 (the line is up from the start)
  CHECK(fdc.read_data() == 0xC0);
  (void)fdc.read_data();
  fdc.clock(64);
  CHECK_FALSE(fdc.int_pending());
  for (const std::uint8_t b : std::initializer_list<std::uint8_t>{0x0F, 0x00, 0x2E}) {  // Seek to 46
    fdc.write_data(b);
  }
  fdc.clock(kHz);
  fdc.write_data(0x08);
  const auto st0 = fdc.read_data();
  CHECK(st0 == kSt0Se);  // normal termination: no NR
  CHECK(fdc.read_data() == 46);
  CHECK(drive.current_cylinder() == 46);
  for (const std::uint8_t b : std::initializer_list<std::uint8_t>{0x07, 0x00}) {  // Recalibrate
    fdc.write_data(b);
  }
  fdc.clock(kHz);
  fdc.write_data(0x08);
  CHECK(fdc.read_data() == kSt0Se);
  CHECK(fdc.read_data() == 0);
  CHECK(drive.track0());
  fdc.write_data(0x04);
  fdc.write_data(0x00);
  const auto st3 = fdc.read_data();
  CHECK((st3 & (kSt3Ry | kSt3T0)) == (kSt3Ry | kSt3T0));
  // no disk to read: NR
  for (const std::uint8_t b : std::initializer_list<std::uint8_t>{0x4A, 0x00}) {
    fdc.write_data(b);
  }
  int guard = 0;
  while ((fdc.read_status() & (kRqm | kDio)) != (kRqm | kDio)) {
    fdc.clock(64);
    REQUIRE(++guard < 1'000'000);
  }
  CHECK((fdc.read_data() & kSt0Nr) == kSt0Nr);
}

// Vitrine: with N = 0 the data length is DTL (Kevin Thacker's fdctest3, "read data (all dtl)")
TEST_CASE("uPD765 Read Data with N = 0 transfers DTL bytes of the sector", "[floppy][upd765]") {
  TrackSector small;
  small.r = 1, small.n = 0, small.data = fill(128, 0x5A);
  Rig rig({small});
  rig.send({0x46, 0x00, 0, 0, 1, 0, 1, 0x2A, 0x50});  // N 0, EOT 1, DTL &50
  int bytes = 0;
  for (;;) {
    const auto msr = rig.fdc.read_status();
    if ((msr & kExm) == 0 && (msr & (kRqm | kDio)) == (kRqm | kDio)) {
      break;
    }
    if ((msr & (kRqm | kExm)) == (kRqm | kExm)) {
      CHECK(rig.fdc.read_data() == 0x5A);
      ++bytes;
    } else {
      rig.fdc.clock(16);
    }
  }
  CHECK(bytes == 0x50);
  const auto r = rig.result();
  CHECK((r[1] & kSt1En) == kSt1En);  // EOT reached, no TC
  CHECK(r[5] == 1);
}

TEST_CASE("uPD765 Sense Drive Status reports ready and track 0", "[floppy][upd765]") {
  Rig rig;
  rig.send({0x04, 0x00});
  const auto st3 = rig.fdc.read_data();
  CHECK((st3 & kSt3Ry) == kSt3Ry);
  CHECK((st3 & kSt3T0) == kSt3T0);
}

TEST_CASE("A drive spins up and pulses its index once a revolution", "[floppy][upd765]") {
  FloppyDrive drive;
  drive.motor_on = true;
  drive.configure_timing(kHz);
  CHECK_FALSE(drive.at_speed());
  drive.clock(3'600'000);  // just over a second
  CHECK(drive.at_speed());
  CHECK(drive.index());
  const int half = static_cast<int>(static_cast<std::int64_t>(kHz) * 200 / 1000 / 2);
  drive.clock(half);
  CHECK_FALSE(drive.index());
  drive.clock(half);
  CHECK(drive.index());
}

TEST_CASE("uPD765 Read Deleted Data reads a deleted sector; Read Data flags its Control Mark",
          "[floppy][upd765]") {
  Rig rig({sector(1, 0x11), sector(2, 0x22, true)});
  rig.send({0x4C, 0x00, 0, 0, 2, 2, 2, 0x2A, 0xFF});
  for (const auto b : rig.read_exec(512)) {
    REQUIRE(b == 0x22);
  }
  CHECK((rig.result()[2] & 0x40) == 0);
  rig.send({0x46, 0x00, 0, 0, 2, 2, 2, 0x2A, 0xFF});
  CHECK(rig.read_exec(512)[0] == 0x22);
  const auto r = rig.result();
  CHECK((r[2] & 0x40) == 0x40);
  // the deleted sector was EOT: End of Cylinder, so an abnormal end (fdc_write "change data mark", a 6128)
  CHECK(r[1] == kSt1En);
  CHECK((r[0] & 0xC0) == kSt0Abnormal);
}

TEST_CASE("uPD765 Read Deleted Data reads on through normal sectors to EOT; Read Data stops at a deleted one",
          "[floppy][upd765]") {
  // Speedlock 1989 (Chase HQ): READ DELETED DATA over C2-C7 with C2-C4 normal and C5-C7 deleted, its
  // next stage read as one block. A normal sector sets CM but the read carries on.
  Rig rig({sector(1, 0x11), sector(2, 0x22), sector(3, 0x33, true), sector(4, 0x44, true)});
  rig.send({0x4C, 0x00, 0, 0, 2, 2, 4, 0x2A, 0xFF});
  const auto data = rig.read_exec(3 * 512);
  CHECK(data[0] == 0x22);
  CHECK(data[512] == 0x33);
  CHECK(data[1024] == 0x44);
  const auto r = rig.result();
  CHECK((r[2] & 0x40) == 0x40);         // CM: a normal sector was read
  CHECK((r[1] & kSt1En) == kSt1En);     // and on to EOT
  CHECK(r[5] == 4);
  // READ DATA meeting a deleted sector stops there
  rig.send({0x46, 0x00, 0, 0, 2, 2, 4, 0x2A, 0xFF});
  (void)rig.read_exec(2 * 512);
  const auto r2 = rig.result();
  CHECK((r2[2] & 0x40) == 0x40);
  CHECK((r2[1] & kSt1En) == 0);
  CHECK(r2[5] == 3);
}

TEST_CASE("uPD765 Read Data with SK skips a deleted sector and still sets Control Mark", "[floppy][upd765]") {
  // The data sheet's table for SK = 1: a deleted sector isn't read, CM is set, and the command goes on. Electronic
  // Arts' loader (Super Boulder Dash, IBM PC) asks the BIOS for a deleted sector and looks for CM.
  Rig rig({sector(1, 0x11), sector(2, 0x22, true), sector(3, 0x33), sector(4, 0x44, true)});
  const auto read_until_tc = [&](std::uint8_t first) {
    rig.send({0x66, 0x00, 0, 0, first, 2, 4, 0x2A, 0xFF});
    const auto data = rig.read_exec(512);
    rig.fdc.terminal_count();
    auto r = rig.result();
    r.push_back(data[0]);
    return r;
  };
  // sector 2 is skipped, 3 read in its place
  CHECK(read_until_tc(2) == std::vector<std::uint8_t>{0x00, 0x00, 0x40, 0, 0, 4, 2, 0x33});
  // the deleted sectors after the one wanted are never reached
  CHECK(read_until_tc(1) == std::vector<std::uint8_t>{0x00, 0x00, 0x00, 0, 0, 2, 2, 0x11});
  CHECK(read_until_tc(3) == std::vector<std::uint8_t>{0x00, 0x00, 0x00, 0, 0, 4, 2, 0x33});
  // without TC, to EOT
  rig.send({0x66, 0x00, 0, 0, 1, 2, 4, 0x2A, 0xFF});
  const auto data = rig.read_exec(2 * 512);
  CHECK(data[512] == 0x33);
  const auto r = rig.result();
  CHECK(r[1] == kSt1En);
  CHECK(r[2] == 0x40);
}

TEST_CASE("uPD765 Read Data of a sector whose ID has a CRC error ends there with Data Error alone", "[floppy][upd765]") {
  // The data sheet: DE without DD, and the command ends. Electronic Arts' loader wants ST0 &40, ST1 &20, ST2 0 of a
  // deleted sector whose ID and data are both damaged.
  auto bad = sector(2, 0x22, true);
  bad.id_crc_error = true;
  bad.data_crc_error = true;
  Rig rig({sector(1, 0x11), bad, sector(3, 0x33)});
  rig.send({0x66, 0x00, 0, 0, 2, 2, 3, 0x2A, 0xFF});
  CHECK(rig.result() == std::vector<std::uint8_t>{0x40, 0x20, 0x00, 0, 0, 2, 2});
  // reached after a good sector: that one's data, then the error
  rig.send({0x66, 0x00, 0, 0, 1, 2, 3, 0x2A, 0xFF});
  CHECK(rig.read_exec(512)[0] == 0x11);
  CHECK(rig.result() == std::vector<std::uint8_t>{0x40, 0x20, 0x00, 0, 0, 2, 2});
  // and not reached when TC ends the command first
  rig.send({0x66, 0x00, 0, 0, 1, 2, 3, 0x2A, 0xFF});
  (void)rig.read_exec(512);
  rig.fdc.terminal_count();
  CHECK(rig.result() == std::vector<std::uint8_t>{0x00, 0x00, 0x00, 0, 0, 2, 2});
}

TEST_CASE("uPD765 Write Data round-trips through the flux", "[floppy][upd765]") {
  Rig rig;
  rig.send({0x45, 0x00, 0, 0, 1, 2, 1, 0x2A, 0xFF});
  CHECK((rig.fdc.read_status() & kDio) == 0);  // host to FDC
  rig.write_exec(fill(512, 0x55));
  const auto r = rig.result();
  CHECK((r[0] & 0xC0) == kSt0Abnormal);
  CHECK((r[1] & kSt1En) == kSt1En);
  rig.send({0x46, 0x00, 0, 0, 1, 2, 1, 0x2A, 0xFF});
  for (const auto b : rig.read_exec(512)) {
    REQUIRE(b == 0x55);
  }
  rig.result();
}

TEST_CASE("uPD765 Write Data stopped by TC ends normally with the next sector", "[floppy][upd765]") {
  Rig rig;
  // R 1 to EOT 2, 512-byte sectors: write the first sector, then pulse TC (the Sord FD-5's &50 and the MSX
  // TC8566AF's CR1 do this after each block).
  rig.send({0x45, 0x00, 0, 0, 1, 2, 2, 0x2A, 0xFF});
  rig.write_exec(fill(512, 0x55));
  rig.fdc.terminal_count();
  CHECK_FALSE(rig.fdc.int_pending()); // the sector's CRC is still to be written
  const auto r = rig.result();
  CHECK((r[0] & 0xC0) == 0);
  CHECK((r[1] & kSt1En) == 0);
  CHECK(r[3] == 0);
  CHECK(r[5] == 2);
  // The first sector is on the track; the second was not asked for and keeps its old data.
  rig.send({0x46, 0x00, 0, 0, 1, 2, 1, 0x2A, 0xFF});
  for (const auto b : rig.read_exec(512)) {
    CHECK(b == 0x55);
  }
  rig.result();
  rig.send({0x46, 0x00, 0, 0, 2, 2, 2, 0x2A, 0xFF});
  for (const auto b : rig.read_exec(512)) {
    CHECK(b == 0x22);
  }
  rig.result();
}

TEST_CASE("uPD765 Write Data on a protected disk reports Not Writable", "[floppy][upd765]") {
  Rig rig({sector(1, 0x11)}, true);
  rig.send({0x45, 0x00, 0, 0, 1, 2, 1, 0x2A, 0xFF});
  CHECK((rig.fdc.read_status() & kExm) == 0);
  CHECK((rig.result()[1] & kSt1Nw) == kSt1Nw);
}

TEST_CASE("uPD765 Format lays down sectors of the filler byte", "[floppy][upd765]") {
  Rig rig;
  rig.send({0x4D, 0x00, 2, 3, 0x2A, 0xE5});  // N, SC, GPL, filler
  rig.write_exec({0, 0, 1, 2, 0, 0, 2, 2, 0, 0, 3, 2});
  rig.result();
  rig.send({0x46, 0x00, 0, 0, 3, 2, 3, 0x2A, 0xFF});
  for (const auto b : rig.read_exec(512)) {
    REQUIRE(b == 0xE5);
  }
  rig.result();
}

TEST_CASE("uPD765 Format with SC = 0 formats 256 sectors (fdctest3 \"format (all SC)\", a 6128)",
          "[floppy][upd765]") {
  Rig rig;
  rig.send({0x4D, 0x00, 0, 0, 0x2A, 0xE5});  // N 0, SC 0
  int taken = 0;
  for (int guard = 0; guard < 50'000'000; guard += 64) {
    const auto st = rig.fdc.read_status();
    if ((st & (kRqm | kDio | kExm)) == (kRqm | kDio)) {
      break;  // the result phase
    }
    if ((st & (kRqm | kDio | kExm)) == (kRqm | kExm)) {
      rig.fdc.write_data(static_cast<std::uint8_t>(taken / 4 + 1));
      ++taken;
    } else {
      rig.fdc.clock(64);
    }
  }
  CHECK(taken == 1024);
  CHECK((rig.result()[0] & 0xC0) == 0);
}

namespace {
// FORMAT with the given N and IDs, the host giving each ID byte when asked; returns the result.
std::vector<std::uint8_t> format_track(Rig& rig, std::uint8_t n, const std::vector<std::array<std::uint8_t, 4>>& ids) {
  rig.send({0x4D, 0x00, n, static_cast<std::uint8_t>(ids.size()), 0x2A, 0xE5});
  std::size_t given = 0;
  for (int guard = 0; guard < 50'000'000; guard += 64) {
    const auto st = rig.fdc.read_status();
    if ((st & (kRqm | kDio | kExm)) == (kRqm | kDio)) {
      break;
    }
    if ((st & (kRqm | kDio | kExm)) == (kRqm | kExm) && given < ids.size() * 4) {
      rig.fdc.write_data(ids[given / 4][given % 4]);
      ++given;
    } else {
      rig.fdc.clock(64);
    }
  }
  return rig.result();
}
} // namespace

TEST_CASE("uPD765 Format longer than a revolution wraps over its own start (fdc_read \"read id (formatted "
          "unformatted)\", a 6128)",
          "[floppy][upd765]") {
  SECTION("one 16K sector: the data field runs over the ID, and READ ID finds none") {
    Rig rig;
    const auto f = format_track(rig, 7, {{8, 0, 1, 7}});
    CHECK((f[0] & 0xC0) == 0);
    const auto track = rig.drive.current_track(0);
    REQUIRE(track);
    CHECK(track->cell_count() == 100'000);
    rig.send({0x4A, 0x00});
    const auto r = rig.result();
    CHECK((r[0] & 0xC0) == kSt0Abnormal);
    CHECK((r[1] & kSt1Ma) == kSt1Ma);
  }
  SECTION("nine 512-byte sectors fit, and all nine read back") {
    Rig rig;
    std::vector<std::array<std::uint8_t, 4>> ids;
    for (std::uint8_t r = 1; r <= 9; ++r) {
      ids.push_back({0, 0, r, 2});
    }
    const auto f = format_track(rig, 2, ids);
    CHECK((f[0] & 0xC0) == 0);
    rig.send({0x46, 0x00, 0, 0, 1, 2, 9, 0x2A, 0xFF});
    (void)rig.read_exec(9 * 512);
    const auto r = rig.result();
    CHECK((r[1] & ~kSt1En) == 0);
    CHECK(r[5] == 9);
  }
}

TEST_CASE("The EME-150's seek keeps to its step floor and settle (fdc_seek, 6128)", "[floppy][upd765]") {
  Rig rig({sector(1, 1)}, false, false, FloppyDriveProfile::kEme150);
  CHECK(rig.drive.profile().cylinders == 40);
  CHECK(rig.drive.track_to_track_ms() == 12);
  CHECK(rig.drive.settle_ms() == 15);
  // 0 to 5: the first step at once, four more 12 ms apart, 15 ms settle = 63 ms
  rig.send({0x0F, 0x00, 0x05});
  const int per_ms = kHz / 1000;
  rig.fdc.clock(60 * per_ms);
  CHECK_FALSE(rig.fdc.int_pending());
  rig.fdc.clock(6 * per_ms);
  CHECK(rig.fdc.int_pending());
  rig.send({0x08});
  CHECK((rig.fdc.read_data() & 0x20) == 0x20);
  CHECK(rig.fdc.read_data() == 5);
  // the head goes past the nominal 40 (over-formatted disks)
  rig.drive.seek_to(41);
  CHECK(rig.drive.current_cylinder() == 41);
}

TEST_CASE("uPD765 SPECIFY's step rate is in 2 ms units, as the 4 MHz chip on a 6128 or +3 (fdc_seek)",
          "[floppy][upd765]") {
  Rig rig({sector(1, 1)}, false, false, FloppyDriveProfile::kEme150);
  rig.send({0x03, 0x0F, 0x03});  // SRT 0: 32 ms a step (16 ms at the datasheet's 8 MHz)
  // 0 to 5: the first step at once, four more 32 ms apart, 15 ms settle = 143 ms
  rig.send({0x0F, 0x00, 0x05});
  const int per_ms = kHz / 1000;
  rig.fdc.clock(140 * per_ms);
  CHECK_FALSE(rig.fdc.int_pending());
  rig.fdc.clock(6 * per_ms);
  CHECK(rig.fdc.int_pending());
}

TEST_CASE("uPD765 FM: the MF bit picks the density; marks of the other aren't seen", "[floppy][upd765]") {
  Rig rig;  // an MFM track
  // FORMAT in FM (MF clear): two 256-byte sectors of &A5
  rig.send({0x0D, 0x00, 1, 2, 0x1B, 0xA5});
  rig.write_exec({0, 0, 1, 1, 0, 0, 2, 1});
  rig.result();
  // READ ID in FM finds them; in MFM it finds no address mark
  rig.send({0x0A, 0x00});
  auto r = rig.result();
  CHECK((r[0] & 0xC0) == 0);
  CHECK(r[6] == 1);
  rig.send({0x4A, 0x00});
  r = rig.result();
  CHECK((r[0] & 0xC0) == kSt0Abnormal);
  CHECK((r[1] & kSt1Ma) == kSt1Ma);
  // READ DATA in FM reads the filler; WRITE DATA in FM writes it back as FM
  rig.send({0x06, 0x00, 0, 0, 2, 1, 2, 0x0E, 0xFF});
  for (const auto b : rig.read_exec(256)) {
    REQUIRE(b == 0xA5);
  }
  rig.result();
  rig.send({0x05, 0x00, 0, 0, 1, 1, 1, 0x0E, 0xFF});
  rig.write_exec(fill(256, 0x3C));
  rig.result();
  rig.send({0x06, 0x00, 0, 0, 1, 1, 1, 0x0E, 0xFF});
  for (const auto b : rig.read_exec(256)) {
    REQUIRE(b == 0x3C);
  }
  rig.result();
  // and READ DATA in MFM finds nothing there
  rig.send({0x46, 0x00, 0, 0, 1, 1, 1, 0x2A, 0xFF});
  r = rig.result();
  CHECK((r[0] & 0xC0) == kSt0Abnormal);
}

TEST_CASE("uPD765 on an MFM-only data separator finds nothing in FM (a 6128, fdc_gen \"read id fm on fm\")",
          "[floppy][upd765]") {
  Rig rig;
  rig.fdc.fm_reads = false;
  rig.send({0x0D, 0x00, 1, 2, 0x1B, 0xA5});  // an FM FORMAT still writes its track
  rig.write_exec({0, 0, 1, 1, 0, 0, 2, 1});
  rig.result();
  rig.send({0x0A, 0x00});  // but an FM READ ID can't read it back
  auto r = rig.result();
  CHECK((r[0] & 0xC0) == kSt0Abnormal);
  CHECK((r[1] & kSt1Ma) == kSt1Ma);
  rig.send({0x4A, 0x00});  // nor can MFM
  r = rig.result();
  CHECK((r[1] & kSt1Ma) == kSt1Ma);
}

TEST_CASE("uPD765 Sense Drive Status and an invalid command raise no interrupt", "[floppy][upd765]") {
  // NEC's data sheet: neither is among the causes of an interrupt. The PC AT's BIOS waits for a seek's right after.
  Rig rig;
  Host host;
  rig.fdc.host = &host;
  rig.send({0x04, 0x00});
  (void)rig.fdc.read_data();
  CHECK(host.edges == 0);
  rig.send({0x00});
  CHECK(rig.fdc.read_data() == 0x80);
  CHECK(host.edges == 0);
}

TEST_CASE("uPD765 Read Data stopped by TC before a sector that isn't there ends normally", "[floppy][upd765]") {
  // The PC AT's BIOS reads one sector with EOT 15 from a disk that has 9.
  Rig rig;
  for (const std::uint8_t first : {std::uint8_t{1}, std::uint8_t{2}}) {
    rig.send({0x46, 0x00, 0, 0, first, 2, 15, 0x2A, 0xFF});
    (void)rig.read_exec(512);
    rig.fdc.terminal_count();
    const auto r = rig.result();
    CHECK((r[0] & 0xC0) == 0);
    CHECK(r[1] == 0);
    CHECK(r[5] == first + 1);
  }
  // Without TC the missing sector is an error.
  rig.send({0x46, 0x00, 0, 0, 2, 2, 15, 0x2A, 0xFF});
  (void)rig.read_exec(512);
  CHECK((rig.result()[1] & kSt1Nd) == kSt1Nd);
}

TEST_CASE("uPD765 Write Data stopped by TC before a sector that isn't there ends normally", "[floppy][upd765]") {
  // The PC AT's BIOS writes the last of a 720 KB disk's 9 sectors with EOT 18.
  Rig rig;
  for (const std::uint8_t first : {std::uint8_t{1}, std::uint8_t{2}}) {
    rig.send({0x45, 0x00, 0, 0, first, 2, 18, 0x2A, 0xFF});
    rig.write_exec(fill(512, 0x55));
    rig.fdc.terminal_count();
    const auto r = rig.result();
    CHECK((r[0] & 0xC0) == 0);
    CHECK(r[1] == 0);
    CHECK(r[5] == first + 1);
  }
  // Without TC the missing sector is an error.
  rig.send({0x45, 0x00, 0, 0, 2, 2, 18, 0x2A, 0xFF});
  rig.write_exec(fill(512, 0x66));
  CHECK((rig.result()[1] & kSt1Nd) == kSt1Nd);
}

TEST_CASE("FloppyDrive: the PC's 360K drive has a stop, the others go on", "[floppy]") {
  FloppyDrive pc(FloppyDriveProfile::kFloppy525Pc360);
  FloppyDrive other(FloppyDriveProfile::kFloppy525);
  for (int i = 0; i < 48; ++i) {
    pc.step(true);
    other.step(true);
  }
  CHECK(pc.current_cylinder() == 41);
  CHECK(other.current_cylinder() == 48);
}

TEST_CASE("uPD765: a seek that moves nothing takes a step's time and doesn't settle", "[floppy][upd765]") {
  Rig rig({sector(1, 0x11)}, false, false, FloppyDriveProfile::kEme150);
  rig.send({0x03, 0xDF, 0x03});
  const auto cycles_to = [&](std::uint8_t cylinder) {
    rig.send({0x0F, 0x00, cylinder});
    int cycles = 0;
    while (!rig.fdc.int_pending()) {
      rig.fdc.clock(64);
      cycles += 64;
      REQUIRE(cycles < kHz);
    }
    rig.send({0x08});
    CHECK(rig.fdc.read_data() == kSt0Se);
    CHECK(rig.fdc.read_data() == cylinder);
    return cycles;
  };
  constexpr int kStep = kHz / 1000 * 12;
  CHECK(cycles_to(1) > kStep + 64 * 4);
  const int nowhere = cycles_to(1);
  CHECK(nowhere >= kStep); // not at once: programs count on being ready for the interrupt
  CHECK(nowhere <= kStep + 64 * 4);
}

TEST_CASE("uPD765: without DMA the INT pin rises for each byte", "[floppy][upd765]") {
  Rig rig;
  rig.send({0x03, 0xDF, 0x03}); // ND
  rig.send({0x46, 0x00, 0, 0, 1, 2, 1, 0x2A, 0xFF});
  CHECK_FALSE(rig.fdc.int_line());
  rig.wait_rqm();
  CHECK(rig.fdc.int_line());
  CHECK_FALSE(rig.fdc.int_pending()); // no interrupt to acknowledge
  (void)rig.fdc.read_data();
  CHECK_FALSE(rig.fdc.int_line());
}

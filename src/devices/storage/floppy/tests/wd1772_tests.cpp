// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The WD1772 against its datasheet (WD177X-00, Jean Louis-Guerin's corrected edition, 2015): the
// motor's spin-up and run-down, the step rates, verify, read and write sector with their byte timing,
// Lost Data, record type and CRC, Record Not Found, read address, read and write track, force
// interrupt, write protect, the registers while busy, and a savestate in the middle of a read.

#include "devices/storage/floppy/controllers/wd1772/wd1772.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/media/flux_disk.h"
#include "devices/storage/floppy/media/mfm_format.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cstdint>
#include <memory>
#include <vector>

using namespace vitrine;
using namespace vitrine::devices;

namespace {

constexpr std::int64_t kHz = 3'546'900;
constexpr std::uint8_t kBusy = 0x01, kDrq = 0x02, kLost = 0x04, kTrack0 = 0x04, kCrc = 0x08, kRnf = 0x10,
                       kRecordType = 0x20, kSpunUp = 0x20, kWp = 0x40, kMotor = 0x80;
constexpr std::int64_t kRevolution = kHz / 5;  // 300 rpm

std::int64_t ms(double m) { return static_cast<std::int64_t>(static_cast<double>(kHz) * m / 1000.0); }

std::uint8_t pattern(int c, int h, int r, int i) { return static_cast<std::uint8_t>(c * 7 + h * 61 + r * 13 + i); }

TrackSector make_sector(int c, int h, int r) {
  TrackSector s;
  s.c = static_cast<std::uint8_t>(c);
  s.h = static_cast<std::uint8_t>(h);
  s.r = static_cast<std::uint8_t>(r);
  s.n = 2;
  for (int i = 0; i < 512; ++i) {
    s.data.push_back(pattern(c, h, r, i));
  }
  return s;
}

// An MGT-shaped disk: 80 cylinders, two sides, ten 512-byte sectors (1-10), in one revolution.
std::shared_ptr<FluxDisk> make_disk() {
  auto disk = std::make_shared<FluxDisk>();
  for (int c = 0; c < 80; ++c) {
    for (int h = 0; h < 2; ++h) {
      std::vector<TrackSector> sectors;
      for (int r = 1; r <= 10; ++r) {
        sectors.push_back(make_sector(c, h, r));
      }
      disk->set_track(c, h, mfm_format::build_standard_track(sectors, 24));
    }
  }
  return disk;
}

struct Rig {
  FloppyDrive drive{FloppyDriveProfile::kFloppy35};
  Wd1772 fdc;
  std::int64_t now = 0;

  explicit Rig(std::shared_ptr<FluxDisk> disk = make_disk()) {
    drive.disk = std::move(disk);
    fdc.drives[0] = &drive;
    fdc.configure_timing(kHz);
    fdc.reset();
    fdc.select(0, 0);
  }

  void run(std::int64_t cycles, int slice = 64) {
    while (cycles > 0) {
      const int step = static_cast<int>(std::min<std::int64_t>(cycles, slice));
      fdc.clock(step);
      now += step;
      cycles -= step;
    }
  }
  // the time until the command ends (the busy bit, polled)
  std::int64_t until_idle(std::int64_t limit = kHz * 10) {
    const auto start = now;
    while ((fdc.read(0) & kBusy) != 0) {
      run(64);
      REQUIRE(now - start < limit);
    }
    return now - start;
  }
  void command(std::uint8_t c) { fdc.write(0, c); }
  // the motor on and up to speed, the head on `cylinder`
  void ready_at(int cylinder) {
    command(0x08);  // restore, h = 1
    until_idle();
    run(ms(450));  // the drive spins up (kFloppy35: 400 ms)
    fdc.write(3, static_cast<std::uint8_t>(cylinder));
    command(0x18);  // seek, h = 1
    until_idle();
  }
  // a read command's bytes, taken as DRQ comes up; `poll` cycles between looks
  std::vector<std::uint8_t> read_bytes(int poll = 32, std::vector<std::int64_t>* times = nullptr) {
    std::vector<std::uint8_t> out;
    for (;;) {
      const auto s = fdc.read(0);
      if ((s & kDrq) != 0) {
        out.push_back(fdc.read(3));
        if (times != nullptr) {
          times->push_back(now);
        }
      } else if ((s & kBusy) == 0) {
        return out;
      }
      run(poll, poll);
      REQUIRE(out.size() < 20'000u);
    }
  }
};

} // namespace

TEST_CASE("WD1772 a command with h = 0 turns the motor on and waits six index pulses", "[floppy][wd1772]") {
  Rig rig;
  rig.drive.seek_to(5);
  CHECK((rig.fdc.read(0) & kMotor) == 0);
  rig.command(0x00);  // restore, h = 0, 6 ms
  rig.run(ms(300));
  CHECK((rig.fdc.read(0) & kMotor) == kMotor);
  CHECK(rig.drive.current_cylinder() == 5);  // nothing moves until the spindle is up
  const auto took = ms(300) + rig.until_idle();
  // the drive's 400 ms to speed, six revolutions, five steps
  CHECK(took > ms(400) + 5 * kRevolution);
  CHECK(took < ms(400) + 7 * kRevolution + ms(40));
  const auto s = rig.fdc.read(0);
  CHECK((s & kSpunUp) == kSpunUp);
  CHECK((s & kTrack0) == kTrack0);
  CHECK(rig.fdc.track_register() == 0);
  CHECK(rig.fdc.intrq() == false);  // the status read cleared it
}

// The motor already on (a Force Interrupt turns it on), a Read Address with h = 1 skips the spin-up, and its search
// starts while the drive is still coming up to speed: the IDs are read as soon as they come past the head. (UNI-DOS's
// boot: &D0, then &C4 straight away, and a Force Interrupt if no ID has come within about 1.2 seconds.)
TEST_CASE("WD1772 a search begun as the drive comes up to speed finds the IDs once it's there", "[floppy][wd1772]") {
  Rig rig;
  rig.command(0xD0);  // force interrupt: the motor on
  rig.run(ms(1));
  REQUIRE((rig.fdc.read(0) & kMotor) == kMotor);
  rig.command(0xCC);  // read address, h = 1, e: 15 ms to settle
  const auto bytes = rig.read_bytes();
  // the drive's 400 ms to speed, then the next ID: within a revolution of it
  CHECK(rig.now < ms(400) + kRevolution + ms(20));
  REQUIRE(bytes.size() == 6);
  CHECK(bytes[0] == 0);  // track 0
  CHECK(bytes[3] == 2);  // 512 bytes
  CHECK((rig.fdc.read(0) & (kRnf | kCrc)) == 0);
}

TEST_CASE("WD1772 a search goes on when the machine changes to the disk's density", "[floppy][wd1772]") {
  Rig rig;
  rig.ready_at(0);
  rig.fdc.set_high_density(true); // the disk is double density
  rig.command(0xC8);              // read address
  rig.run(kRevolution / 2);
  REQUIRE((rig.fdc.read(0) & kBusy) != 0);
  rig.fdc.set_high_density(false); // the command still running, as the Sprinter's BIOS does it
  const auto bytes = rig.read_bytes();
  REQUIRE(bytes.size() == 6);
  CHECK(bytes[3] == 2); // 512 bytes
  CHECK((rig.fdc.read(0) & (kRnf | kCrc)) == 0);
}

TEST_CASE("WD1772 steps at 6, 12, 2 and 3 ms", "[floppy][wd1772]") {
  for (const auto& [rate, step_ms] : {std::pair{0, 6}, {1, 12}, {2, 2}, {3, 3}}) {
    INFO("rate " << rate);
    Rig rig;
    rig.ready_at(0);
    rig.fdc.write(3, 10);
    const auto start = rig.now;
    rig.command(static_cast<std::uint8_t>(0x18 | rate));
    const auto took = rig.until_idle();
    (void)start;
    CHECK(rig.drive.current_cylinder() == 10);
    CHECK(rig.fdc.track_register() == 10);
    CHECK(took >= ms(10.0 * step_ms) - ms(0.5));
    CHECK(took <= ms(10.0 * step_ms) + ms(1.0));
  }
}

TEST_CASE("WD1772 verify finds the track, or gives Seek Error after six index pulses", "[floppy][wd1772]") {
  Rig rig;
  rig.ready_at(0);
  rig.fdc.write(3, 5);
  rig.command(0x1C);  // seek, verify, h = 1
  auto took = rig.until_idle();
  CHECK((rig.fdc.read(0) & (kRnf | kCrc)) == 0);
  CHECK(rig.drive.current_cylinder() == 5);
  CHECK(took >= ms(5 * 6 + 15));  // the steps, the 15 ms settle, then the first ID
  CHECK(took <= ms(5 * 6 + 15) + kRevolution / 8);
  // the track register says 7 where the head is on 5: seeking to 9 takes it to cylinder 7
  rig.fdc.write(1, 7);
  rig.fdc.write(3, 9);
  rig.command(0x1C);
  took = rig.until_idle();
  CHECK(rig.drive.current_cylinder() == 7);
  CHECK((rig.fdc.read(0) & kRnf) == kRnf);  // Seek Error
  CHECK(took >= 5 * kRevolution);
  CHECK(took <= 6 * kRevolution + ms(30));
}

TEST_CASE("WD1772 step, step in and out move the head, and the track register only with u", "[floppy][wd1772]") {
  Rig rig;
  rig.ready_at(3);
  rig.command(0x48);  // step in, no update
  rig.until_idle();
  CHECK(rig.drive.current_cylinder() == 4);
  CHECK(rig.fdc.track_register() == 3);
  rig.command(0x58);  // step in, update
  rig.until_idle();
  CHECK(rig.drive.current_cylinder() == 5);
  CHECK(rig.fdc.track_register() == 4);
  rig.command(0x78);  // step out, update
  rig.until_idle();
  CHECK(rig.drive.current_cylinder() == 4);
  CHECK(rig.fdc.track_register() == 3);
  rig.command(0x38);  // step, the same way as the last (out), update
  rig.until_idle();
  CHECK(rig.drive.current_cylinder() == 3);
  CHECK(rig.fdc.track_register() == 2);
}

TEST_CASE("WD1772 reads a sector a byte every 32 us", "[floppy][wd1772]") {
  Rig rig;
  rig.ready_at(3);
  rig.fdc.select(0, 1);
  rig.fdc.write(2, 4);
  rig.command(0x88);  // read sector, h = 1
  std::vector<std::int64_t> times;
  const auto data = rig.read_bytes(16, &times);
  REQUIRE(data.size() == 512u);
  for (int i = 0; i < 512; ++i) {
    REQUIRE(data[static_cast<std::size_t>(i)] == pattern(3, 1, 4, i));
  }
  // 511 byte times: 32 us each (the track's cells spread over 200 ms, so within a percent)
  const double per_byte = static_cast<double>(times.back() - times.front()) / 511.0;
  CHECK(per_byte > 0.97 * static_cast<double>(kHz) * 32e-6);
  CHECK(per_byte < 1.03 * static_cast<double>(kHz) * 32e-6);
  CHECK((rig.fdc.read(0) & (kLost | kCrc | kRnf | kRecordType)) == 0);
}

TEST_CASE("WD1772 a byte not taken before the next comes is lost; the read goes on", "[floppy][wd1772]") {
  Rig rig;
  rig.ready_at(2);
  rig.fdc.write(2, 1);
  rig.command(0x88);
  std::vector<std::uint8_t> got;
  while (got.size() < 100) {
    if ((rig.fdc.read(0) & kDrq) != 0) {
      got.push_back(rig.fdc.read(3));
    }
    rig.run(16, 16);
  }
  rig.run(ms(1));  // about 30 bytes go by unread
  const auto rest = rig.read_bytes(16);
  CHECK(got.size() + rest.size() < 512u);
  CHECK((rig.fdc.read(0) & kLost) == kLost);
  CHECK((rig.fdc.read(0) & kBusy) == 0);
}

// Atari's TOS selects the other drive for a moment in the middle of a program's own reads (Delirious Demo III hung).
TEST_CASE("WD1772 a drive taken away for a moment spoils the sector, and the next read is good", "[floppy][wd1772]") {
  Rig rig;
  FloppyDrive other{FloppyDriveProfile::kFloppy35};
  if (GENERATE(false, true)) {
    other.disk = make_disk(); // both turn, not in step
  }
  rig.fdc.drives[1] = &other;
  rig.ready_at(3);
  other.clock(static_cast<int>(kRevolution / 3));
  for (int blip = 0; blip < 8; ++blip) {
    CAPTURE(blip);
    rig.fdc.write(2, 4);
    rig.command(0x88);
    std::size_t got = 0;
    const auto start = rig.now;
    for (; (rig.fdc.read(0) & kBusy) != 0; rig.run(16, 16)) {
      REQUIRE(rig.now - start < 2 * kRevolution);
      if ((rig.fdc.read(0) & kDrq) != 0) {
        (void)rig.fdc.read(3);
        if (++got == 100) {
          rig.run(blip * 14, 1);
          rig.fdc.select(1, 0);
          rig.run(120, 1); // longer than a byte
          rig.fdc.select(0, 0);
        }
      }
    }
    CHECK((rig.fdc.read(0) & kCrc) == kCrc);
    rig.fdc.write(2, 5);
    rig.command(0x88);
    const auto data = rig.read_bytes(16);
    REQUIRE(data.size() == 512u);
    CHECK(data[511] == pattern(3, 0, 5, 511));
    CHECK((rig.fdc.read(0) & (kCrc | kRnf)) == 0);
  }
  // in the search for the sector's ID, too
  for (int blip = 0; blip < 40; ++blip) {
    CAPTURE(blip);
    rig.fdc.write(2, 1);
    rig.command(0x88);
    rig.run(ms(0.7) * blip, 1);
    if ((rig.fdc.read(0) & kDrq) == 0) {
      rig.fdc.select(-1, 0);
      rig.run(1000, 1);
      rig.fdc.select(0, 0);
    }
    CHECK(rig.until_idle() < 3 * kRevolution);
    CHECK((rig.fdc.read(0) & kRnf) == 0);
  }
}

TEST_CASE("WD1772 reports a deleted data mark in S5 and a bad data CRC in S3", "[floppy][wd1772]") {
  auto disk = make_disk();
  std::vector<TrackSector> sectors;
  for (int r = 1; r <= 10; ++r) {
    sectors.push_back(make_sector(0, 0, r));
  }
  sectors[1].deleted = true;
  sectors[2].data_crc_error = true;
  disk->set_track(0, 0, mfm_format::build_standard_track(sectors, 24));
  Rig rig(disk);
  rig.ready_at(0);
  rig.fdc.write(2, 2);
  rig.command(0x88);
  CHECK(rig.read_bytes().size() == 512u);
  auto s = rig.fdc.read(0);
  CHECK((s & kRecordType) == kRecordType);
  CHECK((s & kCrc) == 0);
  rig.fdc.write(2, 3);
  rig.command(0x88);
  CHECK(rig.read_bytes().size() == 512u);
  s = rig.fdc.read(0);
  CHECK((s & kCrc) == kCrc);
  CHECK((s & kRecordType) == 0);
}

TEST_CASE("WD1772 a sector not on the track is Record Not Found after six index pulses", "[floppy][wd1772]") {
  Rig rig;
  rig.ready_at(1);
  rig.fdc.write(2, 11);
  rig.command(0x88);
  const auto took = rig.until_idle();
  CHECK((rig.fdc.read(0) & kRnf) == kRnf);
  CHECK(took >= 5 * kRevolution);
  CHECK(took <= 6 * kRevolution + ms(1));
  // and a sector there, with the track register wrong, is not found either (the 1772 compares C)
  rig.fdc.write(1, 9);
  rig.fdc.write(2, 3);
  rig.command(0x88);
  rig.until_idle();
  CHECK((rig.fdc.read(0) & kRnf) == kRnf);
}

TEST_CASE("WD1772 a multiple-sector read reads on to the end of the track, then Record Not Found",
          "[floppy][wd1772]") {
  Rig rig;
  rig.ready_at(6);
  rig.fdc.write(2, 8);
  rig.command(0x98);  // read sector, m
  const auto data = rig.read_bytes();
  REQUIRE(data.size() == 3u * 512u);
  CHECK(data[0] == pattern(6, 0, 8, 0));
  CHECK(data[512] == pattern(6, 0, 9, 0));
  CHECK(data[1024 + 511] == pattern(6, 0, 10, 511));
  CHECK((rig.fdc.read(0) & kRnf) == kRnf);
  CHECK(rig.fdc.sector_register() == 11);
}

TEST_CASE("WD1772 writes a sector that reads back; Lost Data if the first byte doesn't come",
          "[floppy][wd1772]") {
  Rig rig;
  rig.ready_at(4);
  rig.fdc.write(2, 5);
  rig.command(0xA8);  // write sector, h = 1
  int given = 0;
  while ((rig.fdc.read(0) & kBusy) != 0) {
    if ((rig.fdc.read(0) & kDrq) != 0) {
      rig.fdc.write(3, static_cast<std::uint8_t>(0xC0 ^ given++));
    }
    rig.run(16, 16);
  }
  CHECK(given == 512);
  CHECK((rig.fdc.read(0) & (kLost | kWp | kRnf)) == 0);
  rig.command(0x88);
  const auto back = rig.read_bytes();
  REQUIRE(back.size() == 512u);
  for (int i = 0; i < 512; ++i) {
    REQUIRE(back[static_cast<std::size_t>(i)] == static_cast<std::uint8_t>(0xC0 ^ i));
  }
  CHECK((rig.fdc.read(0) & kCrc) == 0);
  // every other sector still reads, its ID and CRC intact (the write fitted its own field)
  WeakBitRng rng;
  const auto sectors = mfm_format::decode_sectors(*rig.drive.disk->track(4, 0), rng);
  REQUIRE(sectors.size() == 10u);
  for (const auto& s : sectors) {
    CHECK(s.id_crc_ok);
    CHECK(s.data_crc_ok);
  }
  // no first byte: the command ends with Lost Data and the sector is as it was
  rig.fdc.write(2, 6);
  rig.command(0xA8);
  rig.until_idle();
  CHECK((rig.fdc.read(0) & kLost) == kLost);
  rig.command(0x88);
  CHECK(rig.read_bytes()[0] == pattern(4, 0, 6, 0));
}

TEST_CASE("WD1772 a Force Interrupt after a write's last byte keeps the sector only where asked", "[floppy][wd1772]") {
  for (const bool keeps : {false, true}) {
    for (const int bytes : {512, 511}) { // all of the sector, and all but one byte
      INFO(keeps << " " << bytes);
      Rig rig;
      rig.fdc.set_force_keeps_whole_sector(keeps);
      rig.ready_at(4);
      rig.fdc.write(2, 5);
      rig.command(0xB8);  // write several sectors, h = 1
      int given = 0;
      while (given < bytes) {
        if ((rig.fdc.read(0) & kDrq) != 0) {
          rig.fdc.write(3, static_cast<std::uint8_t>(0xC0 ^ given++));
        }
        rig.run(16, 16);
        REQUIRE((rig.fdc.read(0) & kBusy) != 0);
      }
      rig.command(0xD0);
      CHECK((rig.fdc.read(0) & kBusy) == 0);
      rig.command(0x88);
      const auto back = rig.read_bytes();
      REQUIRE(back.size() == 512u);
      const bool written = keeps && bytes == 512;
      CHECK(back[0] == (written ? 0xC0 : pattern(4, 0, 5, 0)));
      CHECK(back[511] == (written ? static_cast<std::uint8_t>(0xC0 ^ 511) : pattern(4, 0, 5, 511)));
      CHECK((rig.fdc.read(0) & kCrc) == 0);
    }
  }
}

TEST_CASE("WD1772 writes deleted data with a0, and a protected disk ends a write at once", "[floppy][wd1772]") {
  Rig rig;
  rig.ready_at(2);
  rig.fdc.write(2, 7);
  rig.command(0xA9);  // write sector, deleted mark
  while ((rig.fdc.read(0) & kBusy) != 0) {
    if ((rig.fdc.read(0) & kDrq) != 0) {
      rig.fdc.write(3, 0x55);
    }
    rig.run(16, 16);
  }
  rig.command(0x88);
  CHECK(rig.read_bytes().size() == 512u);
  CHECK((rig.fdc.read(0) & kRecordType) == kRecordType);
  rig.drive.disk->write_protected = true;
  rig.command(0xA8);
  const auto took = rig.until_idle();
  CHECK(took < ms(1));
  CHECK((rig.fdc.read(0) & kWp) == kWp);
  CHECK((rig.fdc.read(0) & kDrq) == 0);
}

TEST_CASE("WD1772 read address gives the next ID and puts its track in the sector register",
          "[floppy][wd1772]") {
  Rig rig;
  rig.ready_at(12);
  rig.fdc.select(0, 1);
  rig.command(0xC8);  // read address, h = 1
  const auto id = rig.read_bytes();
  REQUIRE(id.size() == 6u);
  CHECK(id[0] == 12);
  CHECK(id[1] == 1);
  CHECK(id[2] >= 1);
  CHECK(id[2] <= 10);
  CHECK(id[3] == 2);
  const auto crc = mfm_format::id_field_crc(id[0], id[1], id[2], id[3]);
  CHECK(id[4] == static_cast<std::uint8_t>(crc >> 8));
  CHECK(id[5] == static_cast<std::uint8_t>(crc));
  CHECK(rig.fdc.sector_register() == 12);
  CHECK((rig.fdc.read(0) & (kCrc | kRnf)) == 0);
}

TEST_CASE("WD1772 read track gives the bytes from index to index, synchronised on the marks",
          "[floppy][wd1772]") {
  Rig rig;
  rig.ready_at(8);
  rig.command(0xE8);  // read track, h = 1
  const auto bytes = rig.read_bytes(16);
  CHECK(bytes.size() > 6000u);
  CHECK(bytes.size() < 6400u);
  // The first A1 of each run comes back as C2: its cells, a few early, are the C2 sync's pattern, and
  // the address mark detector takes the first sync it sees - the datasheet's "false synchronization
  // on C2". Data can do the same: an ID whose R and N are 03 02 reads C2 for its N, the detector
  // resynchronising on cells that, off alignment, are C2's. So each ID is found, with its track.
  int ids = 0;
  for (std::size_t i = 0; i + 7 < bytes.size(); ++i) {
    if ((bytes[i] == 0xA1 || bytes[i] == 0xC2) && bytes[i + 1] == 0xA1 && bytes[i + 2] == 0xA1 && bytes[i + 3] == 0xFE) {
      CHECK(bytes[i + 4] == 8);
      ++ids;
    }
  }
  CHECK(ids == 10);
}

TEST_CASE("WD1772 write track formats a track (F5 syncs, F7 CRCs) that reads back sector by sector",
          "[floppy][wd1772]") {
  Rig rig;
  rig.ready_at(20);
  std::vector<std::uint8_t> format(60, 0x4E);
  for (int r = 1; r <= 10; ++r) {
    format.insert(format.end(), 12, 0x00);
    format.insert(format.end(), {0xF5, 0xF5, 0xF5, 0xFE, 20, 0, static_cast<std::uint8_t>(r), 2, 0xF7});
    format.insert(format.end(), 22, 0x4E);
    format.insert(format.end(), 12, 0x00);
    format.insert(format.end(), {0xF5, 0xF5, 0xF5, 0xFB});
    format.insert(format.end(), 512, static_cast<std::uint8_t>(0xE5));
    format.push_back(0xF7);
    format.insert(format.end(), 24, 0x4E);
  }
  rig.command(0xF8);  // write track, h = 1
  std::size_t given = 0;
  while ((rig.fdc.read(0) & kBusy) != 0) {
    if ((rig.fdc.read(0) & kDrq) != 0) {
      rig.fdc.write(3, given < format.size() ? format[given] : 0x4E);
      ++given;
    }
    rig.run(16, 16);
  }
  CHECK((rig.fdc.read(0) & (kLost | kWp)) == 0);
  WeakBitRng rng;
  const auto sectors = mfm_format::decode_sectors(*rig.drive.disk->track(20, 0), rng);
  REQUIRE(sectors.size() == 10u);
  for (int r = 0; r < 10; ++r) {
    const auto& s = sectors[static_cast<std::size_t>(r)];
    CHECK(s.c == 20);
    CHECK(s.r == r + 1);
    CHECK(s.id_crc_ok);
    CHECK(s.data_crc_ok);
    CHECK(s.data == std::vector<std::uint8_t>(512, 0xE5));
  }
  // and the controller reads its own format
  rig.fdc.write(2, 7);
  rig.command(0x88);
  CHECK(rig.read_bytes() == std::vector<std::uint8_t>(512, 0xE5));
  // a first byte that doesn't come within three byte times: Lost Data, nothing written
  rig.command(0xF8);
  rig.until_idle();
  CHECK((rig.fdc.read(0) & kLost) == kLost);
}

TEST_CASE("WD1772 force interrupt: D0 stops without INTRQ, D8 32 us on, D4 at each index pulse",
          "[floppy][wd1772]") {
  Rig rig;
  rig.ready_at(0);
  rig.fdc.write(2, 15);  // not there: a long search
  rig.command(0x88);
  rig.run(ms(5));
  CHECK(rig.fdc.busy());
  rig.fdc.write(0, 0xD0);
  CHECK_FALSE(rig.fdc.busy());
  CHECK_FALSE(rig.fdc.intrq());
  CHECK((rig.fdc.read(0) & kRnf) == 0);  // the status bits stay as they were
  rig.fdc.write(0, 0xD8);
  CHECK_FALSE(rig.fdc.intrq());  // not yet: the chip takes 32 us to act on it
  rig.run(ms(0.025));
  CHECK_FALSE(rig.fdc.intrq());
  rig.run(ms(0.010));  // 35 us in all
  CHECK(rig.fdc.intrq());
  (void)rig.fdc.read(0);
  CHECK_FALSE(rig.fdc.intrq());  // a status read clears it (as b2 has it; a real Master's DFS needs it)
  rig.fdc.write(0, 0xD0);
  (void)rig.fdc.read(0);
  CHECK_FALSE(rig.fdc.intrq());
  rig.fdc.write(0, 0xD4);
  CHECK_FALSE(rig.fdc.intrq());
  rig.run(kRevolution + ms(1));
  CHECK(rig.fdc.intrq());
  (void)rig.fdc.read(0);
  CHECK_FALSE(rig.fdc.intrq());
  rig.run(kRevolution + ms(1));
  CHECK(rig.fdc.intrq());  // every index pulse
  rig.fdc.write(0, 0xD0);
}

TEST_CASE("WD1772 registers while busy, INTRQ, and the Type I status lines", "[floppy][wd1772]") {
  Rig rig;
  rig.ready_at(0);
  auto s = rig.fdc.read(0);
  CHECK((s & kTrack0) == kTrack0);
  CHECK((s & kMotor) == kMotor);
  rig.fdc.write(2, 1);
  rig.command(0x88);
  rig.fdc.write(1, 33);  // ignored while busy
  rig.fdc.write(2, 44);
  rig.command(0x08);      // ignored while busy
  CHECK(rig.fdc.track_register() == 0);
  CHECK(rig.fdc.sector_register() == 1);
  CHECK(rig.read_bytes().size() == 512u);
  CHECK((rig.fdc.read(0) & kBusy) == 0);
  // the index pulse shows in a Type I status
  rig.command(0x08);
  rig.until_idle();
  bool saw_index = false;
  for (int i = 0; i < 200 && !saw_index; ++i) {
    saw_index = (rig.fdc.read(0) & 0x02) != 0;
    rig.run(ms(1));
  }
  CHECK(saw_index);
  rig.drive.disk->write_protected = true;
  CHECK((rig.fdc.read(0) & kWp) == kWp);
}

TEST_CASE("WD1772 the motor goes off after nine idle index pulses", "[floppy][wd1772]") {
  Rig rig;
  rig.ready_at(0);
  CHECK(rig.fdc.motor_on());
  rig.run(8 * kRevolution);
  CHECK(rig.fdc.motor_on());
  rig.run(2 * kRevolution);
  CHECK_FALSE(rig.fdc.motor_on());
  CHECK_FALSE(rig.drive.motor_on);
}

// The +D's ROM boots with &D0 and then waits for index pulses (Fuse's wd_fdc behaves so too): Force
// Interrupt turns the motor on, which goes off again after nine idle revolutions.
TEST_CASE("WD1772 force interrupt turns the motor on; the index pulses then show in the status", "[floppy][wd1772]") {
  Rig rig;
  REQUIRE_FALSE(rig.fdc.motor_on());
  rig.command(0xD0);
  CHECK(rig.fdc.motor_on());
  CHECK(rig.drive.motor_on);
  rig.run(ms(450));  // the drive up to speed
  bool seen_index = false, seen_gap = false;
  for (std::int64_t t = 0; t < 2 * kRevolution && !(seen_index && seen_gap); t += 64) {  // two revolutions
    rig.run(64);
    const auto s = rig.fdc.read(0);
    (((s & 0x02) != 0) ? seen_index : seen_gap) = true;
  }
  CHECK(seen_index);
  CHECK(seen_gap);
  rig.run(10 * kRevolution);
  CHECK_FALSE(rig.fdc.motor_on());
}

TEST_CASE("WD1772 state in the middle of a read continues identically", "[floppy][wd1772]") {
  Rig a;
  a.ready_at(9);
  a.fdc.write(2, 2);
  a.command(0x98);  // two sectors and the run to RNF
  std::vector<std::uint8_t> first;
  while (first.size() < 300) {
    if ((a.fdc.read(0) & kDrq) != 0) {
      first.push_back(a.fdc.read(3));
    }
    a.run(16, 16);
  }
  std::vector<std::byte> state;
  {
    auto w = emu::StateArchive::writer(state);
    a.fdc.sync_state(w);
    a.drive.sync_state(w);
    a.drive.disk->sync_writes(w);
  }
  Rig b;
  {
    auto r = emu::StateArchive::reader(state);
    b.fdc.sync_state(r);
    b.drive.sync_state(r);
    b.drive.disk->sync_writes(r);
  }
  b.now = a.now;
  const auto rest_a = a.read_bytes(16);
  const auto rest_b = b.read_bytes(16);
  CHECK(rest_a.size() > 512u);
  CHECK(rest_a == rest_b);
  CHECK(a.fdc.read(0) == b.fdc.read(0));
}

// A rewind: the head has gone to an unformatted track since, and the drive is restored after the chip.
TEST_CASE("WD1772 state taken while it looks for a sector goes on after the head has moved", "[floppy][wd1772]") {
  Rig rig(make_disk());
  rig.ready_at(9);
  rig.fdc.write(2, 5);
  rig.command(0x88);
  rig.run(200);
  REQUIRE((rig.fdc.read(0) & (kBusy | kDrq)) == kBusy); // on its way
  std::vector<std::byte> state;
  {
    auto writer = emu::StateArchive::writer(state);
    rig.fdc.sync_state(writer);
    rig.drive.sync_state(writer);
  }
  const auto expected = rig.read_bytes(16);
  REQUIRE(expected.size() == 512);
  rig.fdc.write(3, 82);
  rig.command(0x18); // a seek
  rig.until_idle();
  {
    auto reader = emu::StateArchive::reader(state);
    rig.fdc.sync_state(reader);
    rig.drive.sync_state(reader);
  }
  CHECK(rig.read_bytes(16) == expected);
}

// For the machines whose DMA controller ends the command.
TEST_CASE("WD1772 end_with_this_sector makes a multiple read end cleanly", "[floppy][wd1772]") {
  Rig rig;
  rig.ready_at(3);
  rig.fdc.write(2, 2);
  rig.command(0x98);
  std::vector<std::uint8_t> bytes;
  while ((rig.fdc.read(0) & kBusy) != 0) {
    if ((rig.fdc.read(0) & kDrq) != 0) {
      bytes.push_back(rig.fdc.read(3));
      if (bytes.size() == 1024) {
        rig.fdc.end_with_this_sector();
      }
    }
    rig.run(16, 16);
    REQUIRE(bytes.size() <= 1024);
  }
  CHECK(bytes.size() == 1024);
  CHECK((rig.fdc.read(0) & (kRnf | kLost | kCrc)) == 0);
}

TEST_CASE("MGT images: .mgt and .img orders, a track a revolution, read through the WD1772", "[floppy][wd1772][mgt]") {
  std::vector<std::uint8_t> mgt(819200);
  for (std::size_t i = 0; i < mgt.size(); ++i) {
    mgt[i] = static_cast<std::uint8_t>((i / 512) * 3 + i);  // each sector its own pattern
  }
  REQUIRE(is_mgt_size(mgt));
  const auto disk = flux_from_mgt(mgt);
  CHECK(disk.cylinders() == 80);
  CHECK(disk.sides() == 2);
  CHECK(disk.track(0, 0)->cell_count() <= 6250 * 16);  // ten sectors in one turn
  CHECK(mgt_from_flux(disk) == mgt);
  // .img: side 0's tracks, then side 1's
  std::vector<std::uint8_t> img(mgt.size());
  for (std::size_t c = 0; c < 80; ++c) {
    for (std::size_t h = 0; h < 2; ++h) {
      std::copy_n(mgt.begin() + static_cast<std::ptrdiff_t>((c * 2 + h) * 5120), 5120,
                  img.begin() + static_cast<std::ptrdiff_t>((h * 80 + c) * 5120));
    }
  }
  CHECK(mgt_from_flux(flux_from_mgt(img, true)) == mgt);
  CHECK(mgt_from_flux(disk, true) == img);
  // cylinder 3, side 1, sector 5 through the controller
  Rig rig(std::make_shared<FluxDisk>(disk));
  rig.ready_at(3);
  rig.fdc.select(0, 1);
  rig.fdc.write(2, 5);
  rig.command(0x88);
  const auto data = rig.read_bytes();
  const auto at = static_cast<std::ptrdiff_t>((3 * 2 + 1) * 5120 + 4 * 512);
  CHECK(data == std::vector<std::uint8_t>(mgt.begin() + at, mgt.begin() + at + 512));
}

TEST_CASE("WD1772 inverted bus complements every register and reads a sector", "[floppy][wd1772]") {
  Rig rig;
  rig.fdc.set_inverted_bus(true);
  const auto invariant = [&](int reg, std::uint8_t value) { rig.fdc.write(reg, static_cast<std::uint8_t>(~value)); };
  const auto raw_status = [&] { return static_cast<std::uint8_t>(~rig.fdc.read(0)); };
  invariant(1, 0x5A);
  CHECK(rig.fdc.track_register() == 0x5A);
  CHECK(rig.fdc.read(1) == static_cast<std::uint8_t>(~0x5A));
  CHECK(rig.fdc.peek(1) == static_cast<std::uint8_t>(~0x5A));
  invariant(2, 0x03);
  CHECK(rig.fdc.sector_register() == 0x03);
  CHECK(rig.fdc.read(2) == static_cast<std::uint8_t>(~0x03));
  const auto until_idle = [&] {
    for (int guard = 0; guard < 200'000 && (raw_status() & kBusy) != 0; ++guard) {
      rig.run(64);
    }
  };
  invariant(0, 0x08);  // restore, h = 1
  until_idle();
  rig.run(ms(450));
  invariant(3, 3);
  invariant(0, 0x18);  // seek
  until_idle();
  invariant(2, 5);
  invariant(0, 0x88);  // read sector, single
  std::vector<std::uint8_t> data;
  for (int guard = 0; guard < 200'000; ++guard) {
    const auto s = raw_status();
    if ((s & kDrq) != 0) {
      data.push_back(static_cast<std::uint8_t>(~rig.fdc.read(3)));
    } else if ((s & kBusy) == 0) {
      break;
    }
    rig.run(32, 32);
  }
  REQUIRE(data.size() == 512u);
  for (int i = 0; i < 512; ++i) {
    REQUIRE(data[static_cast<std::size_t>(i)] == pattern(3, 0, 5, i));
  }
}

TEST_CASE("WD1791 mode puts the drive's READY line in status bit 7 (MZ-1E05)", "[floppy][wd1772]") {
  Rig rig;
  rig.fdc.set_1791(true);
  rig.fdc.select(0, 0);
  CHECK((rig.fdc.read(0) & kMotor) != 0);  // motor off: not ready
  rig.drive.motor_on = true;
  rig.run(ms(100));
  CHECK((rig.fdc.read(0) & kMotor) != 0);  // still spinning up
  rig.run(ms(400));
  CHECK((rig.fdc.read(0) & kMotor) == 0);  // ready
  rig.drive.disk.reset();
  CHECK((rig.fdc.read(0) & kMotor) != 0);  // no disk: not ready
}

TEST_CASE("A command to a drive that isn't ready ends at once where READY is wired", "[floppy][wd1772]") {
  Rig rig;
  rig.fdc.set_2797(true);
  rig.fdc.set_external_motor(true);
  rig.fdc.set_drive_ready(true);
  rig.fdc.select(0, 0);
  rig.fdc.write(0, 0x88); // read a sector, with the motor off
  CHECK_FALSE(rig.fdc.busy());
  CHECK(rig.fdc.intrq());
  CHECK((rig.fdc.read(0) & kMotor) != 0);
  rig.drive.motor_on = true;
  rig.run(ms(1000));
  rig.fdc.write(0, 0x88);
  CHECK(rig.fdc.busy());
  CHECK((rig.fdc.read(0) & kMotor) == 0);
}

TEST_CASE("The 2797 picks the side by the U bit and finds a sector whatever side its ID gives", "[floppy][wd1772]") {
  auto disk = make_disk();
  std::vector<TrackSector> sectors;
  for (int r = 1; r <= 10; ++r) {
    sectors.push_back(make_sector(3, 2, r)); // as MDOS (Didaktik 80) formats the second side
  }
  disk->set_track(3, 1, mfm_format::build_standard_track(sectors, 24));
  Rig rig(disk);
  rig.fdc.set_2797(true);
  rig.fdc.set_external_motor(true);
  rig.fdc.select(0, 0);
  rig.drive.motor_on = true;
  rig.ready_at(3);
  rig.fdc.write(2, 4);
  rig.command(0x8A); // read sector, L and U
  const auto data = rig.read_bytes(16);
  REQUIRE(data.size() == 512u);
  CHECK(data[0] == pattern(3, 2, 4, 0));
  CHECK((rig.fdc.read(0) & (kLost | kCrc | kRnf)) == 0);
}

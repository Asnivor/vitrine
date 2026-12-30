// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// Derived from: BizHawk (not upstream) src/BizHawk.Tests.Emulation.Cores/Floppy/Wd1793FdcTests.cs
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

// The WD1793 (Beta 128 / Pentagon) through its registers, on a disk made in code: Type I seeks, Read
// Sector, Write Sector (round trip through the flux), the write-protect refusal, Read Address
// (rotation and real ID CRCs), Record Not Found after the search, a state round trip, and Write
// Track formatting.

#include "devices/storage/floppy/controllers/wd1793/wd1793.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/media/mfm_format.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <set>
#include <vector>

using namespace vitrine;
using namespace vitrine::devices;

namespace {

constexpr std::uint8_t kBusy = 0x01, kWriteProtect = 0x40, kRnf = 0x10;
constexpr int kCyls = 2, kHeads = 2, kSectors = 16, kSecSize = 256;

// a byte pattern that tells every sector and offset apart
std::vector<std::uint8_t> make_raw() {
  std::vector<std::uint8_t> raw(static_cast<std::size_t>(kCyls * kHeads * kSectors * kSecSize));
  for (std::size_t i = 0; i < raw.size(); ++i) {
    raw[i] = static_cast<std::uint8_t>((i * 31 + 7) & 0xFF);
  }
  return raw;
}

std::size_t raw_offset(int cyl, int side, int sec) {
  return static_cast<std::size_t>(((cyl * kHeads + side) * kSectors + (sec - 1)) * kSecSize);
}

struct Rig {
  FloppyDrive drive{FloppyDriveProfile{kCyls, kHeads, 300}};
  Wd1793 fdc;

  explicit Rig(const std::vector<std::uint8_t>& raw, bool write_protect = false) {
    auto disk = std::make_shared<FluxDisk>(flux_from_raw_sectors(raw, DiskGeometry{kCyls, kHeads, kSectors, kSecSize, 1, 78}));
    disk->write_protected = write_protect;
    drive.disk = disk;
    drive.motor_on = true;
    fdc.drives[0] = &drive;
    fdc.configure_timing(3'546'900);
    fdc.reset();
  }

  void run_until_idle(int guard = 4'000'000) {
    for (int i = 0; i < guard && (fdc.read_status() & kBusy) != 0; i += 16) {
      fdc.clock(16);
    }
  }

  void seek(int side, int cyl) {
    fdc.set_system(0, side, true);
    fdc.write_data(static_cast<std::uint8_t>(cyl));
    fdc.write_command(0x18);  // Seek, no verify, 6 ms
    run_until_idle();
  }

  // a command's data bytes as the host reads them (DRQ polled), to the end of the command
  std::vector<std::uint8_t> read_out(int guard = 4'000'000) {
    std::vector<std::uint8_t> data;
    for (int i = 0; i < guard; ++i) {
      const auto st = fdc.read_status();
      if (fdc.data_request()) {
        data.push_back(fdc.read_data());
      }
      if ((st & kBusy) == 0) {
        break;
      }
      fdc.clock(16);
    }
    if (fdc.data_request()) {
      data.push_back(fdc.read_data());
    }
    return data;
  }

  std::vector<std::uint8_t> read_sector(int side, int cyl, int sec) {
    seek(side, cyl);
    fdc.write_track(static_cast<std::uint8_t>(cyl));
    fdc.write_sector(static_cast<std::uint8_t>(sec));
    fdc.write_command(0x80);  // Read Sector, single
    return read_out();
  }

  std::uint8_t write_sector(int side, int cyl, int sec, const std::vector<std::uint8_t>& payload) {
    seek(side, cyl);
    fdc.write_track(static_cast<std::uint8_t>(cyl));
    fdc.write_sector(static_cast<std::uint8_t>(sec));
    fdc.write_command(0xA0);  // Write Sector, single
    std::size_t p = 0;
    for (int i = 0; i < 4'000'000; ++i) {
      const auto st = fdc.read_status();
      if ((st & kBusy) == 0) {
        break;
      }
      if (fdc.data_request() && p < payload.size()) {
        fdc.write_data(payload[p++]);
      } else {
        fdc.clock(16);
      }
    }
    return fdc.read_status();
  }
};

} // namespace

TEST_CASE("WD1793: Read Sector returns the disk's bytes", "[floppy][wd1793]") {
  const auto raw = make_raw();
  Rig rig(raw);
  for (const auto& [cyl, side, sec] : {std::tuple{0, 0, 1}, {0, 1, 5}, {1, 0, 16}, {1, 1, 9}}) {
    INFO("cyl " << cyl << " side " << side << " sec " << sec);
    const auto got = rig.read_sector(side, cyl, sec);
    REQUIRE(got.size() == static_cast<std::size_t>(kSecSize));
    const auto off = raw_offset(cyl, side, sec);
    for (int i = 0; i < kSecSize; ++i) {
      REQUIRE(got[static_cast<std::size_t>(i)] == raw[off + static_cast<std::size_t>(i)]);
    }
  }
}

TEST_CASE("WD1793: Write Sector round-trips through the flux and leaves its neighbours", "[floppy][wd1793]") {
  const auto raw = make_raw();
  Rig rig(raw);
  std::vector<std::uint8_t> payload(kSecSize);
  for (int i = 0; i < kSecSize; ++i) {
    payload[static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(0xC0 ^ i);
  }
  const auto st = rig.write_sector(1, 1, 7, payload);
  CHECK((st & kBusy) == 0);
  CHECK((st & kRnf) == 0);
  CHECK(rig.read_sector(1, 1, 7) == payload);
  const auto other = rig.read_sector(1, 1, 8);
  const auto off = raw_offset(1, 1, 8);
  REQUIRE(other.size() == static_cast<std::size_t>(kSecSize));
  for (int i = 0; i < kSecSize; ++i) {
    REQUIRE(other[static_cast<std::size_t>(i)] == raw[off + static_cast<std::size_t>(i)]);
  }
}

TEST_CASE("WD1793: writing one sector leaves the track's weak sector weak, until it is written itself",
          "[floppy][wd1793]") {
  Rig rig(make_raw());
  std::vector<TrackSector> sectors(2);
  for (std::size_t i = 0; i < 2; ++i) {
    sectors[i].r = static_cast<std::uint8_t>(i + 1);
    sectors[i].n = 1;
    sectors[i].data.assign(256, 0x33);
  }
  sectors[1].weak_copies = {std::vector<std::uint8_t>(256, 0x0F), std::vector<std::uint8_t>(256, 0xF0)};
  rig.drive.disk->set_track(0, 0, mfm_format::build_standard_track(sectors));
  CHECK(rig.read_sector(0, 0, 2) != rig.read_sector(0, 0, 2));

  const std::vector<std::uint8_t> payload(256, 0x5A);
  (void)rig.write_sector(0, 0, 1, payload);
  CHECK(rig.read_sector(0, 0, 1) == payload);
  CHECK(rig.read_sector(0, 0, 2) != rig.read_sector(0, 0, 2));

  (void)rig.write_sector(0, 0, 2, payload);
  CHECK(rig.read_sector(0, 0, 2) == payload);
}

TEST_CASE("WD1793: Write Sector on a write-protected disk is refused", "[floppy][wd1793]") {
  Rig rig(make_raw(), true);
  const auto st = rig.write_sector(0, 0, 1, std::vector<std::uint8_t>(kSecSize));
  CHECK((st & kWriteProtect) != 0);
}

TEST_CASE("WD1793: Read Address goes round every sector's ID, with real CRCs", "[floppy][wd1793]") {
  Rig rig(make_raw());
  rig.seek(0, 0);
  std::set<std::uint8_t> seen;
  for (int call = 0; call < kSectors; ++call) {
    rig.fdc.write_command(0xC0);  // Read Address
    const auto id = rig.read_out(100'000);
    REQUIRE(id.size() == 6);
    seen.insert(id[2]);
    const auto crc = mfm_format::id_field_crc(id[0], id[1], id[2], id[3]);
    CHECK(id[4] == static_cast<std::uint8_t>(crc >> 8));
    CHECK(id[5] == static_cast<std::uint8_t>(crc & 0xFF));
  }
  CHECK(seen.size() == static_cast<std::size_t>(kSectors));
}

TEST_CASE("WD1793: a Read Address left unread ends only for the machines that ask", "[floppy][wd1793]") {
  constexpr std::uint8_t kLostData = 0x04;
  for (const bool ends : {false, true}) {
    Rig rig(make_raw());
    rig.fdc.unread_address_ends = ends;
    rig.seek(0, 0);
    rig.fdc.write_command(0xC4);
    CHECK((rig.fdc.read_status() & kBusy) != 0);
    rig.run_until_idle(1'000'000); // more than a revolution
    CHECK(((rig.fdc.read_status() & kBusy) == 0) == ends);
    CHECK(((rig.fdc.read_status() & kLostData) != 0) == ends);
    CHECK(rig.fdc.data_request() != ends);
  }
}

TEST_CASE("WD1793: a Force Interrupt can ask for an interrupt at each index pulse", "[floppy][wd1793]") {
  constexpr int kRevolution = 3'546'900 / 5;
  Rig rig(make_raw());
  rig.seek(0, 0);
  for (int cycles = 0; cycles < 6 * kRevolution; cycles += 16) {
    rig.fdc.clock(16); // there are no index pulses until the disk is at its speed, after a second
  }
  const auto interrupts = [&rig] {
    int count = 0;
    for (int cycles = 0; cycles < 4 * kRevolution; cycles += 16) {
      rig.fdc.clock(16);
      if (rig.fdc.int_request()) {
        ++count;
        rig.fdc.read_status();
      }
    }
    return count;
  };
  rig.fdc.write_command(0xD4);
  CHECK_FALSE(rig.fdc.int_request());
  CHECK(interrupts() == 4);
  rig.fdc.write_command(0xD0);
  CHECK(interrupts() == 0);
}

TEST_CASE("WD1793: a missing sector reports Record Not Found after the search", "[floppy][wd1793]") {
  Rig rig(make_raw());
  rig.seek(0, 0);
  rig.fdc.write_track(0);
  rig.fdc.write_sector(99);  // no such sector
  rig.fdc.write_command(0x80);
  int cycles = 0;
  std::uint8_t st = 0;
  for (int i = 0; i < 16'000'000; i += 16) {
    st = rig.fdc.read_status();
    if ((st & kBusy) == 0) {
      break;
    }
    rig.fdc.clock(16);
    cycles += 16;
  }
  CHECK((st & kBusy) == 0);
  CHECK((st & kRnf) != 0);
  INFO("cycles " << cycles);
  CHECK(cycles > 1'000'000);  // several revolutions, not at once
}

TEST_CASE("WD1793: a state round trip restores the registers and the head", "[floppy][wd1793]") {
  const auto raw = make_raw();
  Rig a(raw);
  a.seek(1, 1);
  a.fdc.write_track(1);
  a.fdc.write_sector(5);
  std::vector<std::byte> state;
  {
    auto w = emu::StateArchive::writer(state);
    a.fdc.sync_state(w);
    a.drive.sync_state(w);
  }
  Rig b(raw);
  {
    auto r = emu::StateArchive::reader(state);
    b.fdc.sync_state(r);
    b.drive.sync_state(r);
  }
  CHECK(b.fdc.read_track() == a.fdc.read_track());
  CHECK(b.fdc.read_sector() == a.fdc.read_sector());
  CHECK(b.drive.current_cylinder() == a.drive.current_cylinder());
  // the restored controller reads the right sector without seeking again
  b.fdc.set_system(0, 1, true);
  b.fdc.write_command(0x80);
  const auto got = b.read_out();
  const auto off = raw_offset(1, 1, 5);
  REQUIRE(got.size() == static_cast<std::size_t>(kSecSize));
  for (int i = 0; i < kSecSize; ++i) {
    REQUIRE(got[static_cast<std::size_t>(i)] == raw[off + static_cast<std::size_t>(i)]);
  }
}

TEST_CASE("WD1793: Write Track formats a track that then reads back", "[floppy][wd1793]") {
  Rig rig(make_raw());
  rig.seek(0, 1);
  // an IBM format stream: 16 sectors of &E5, padded to a track
  std::vector<std::uint8_t> stream;
  for (int s = 1; s <= kSectors; ++s) {
    stream.insert(stream.end(), 12, 0x4E);
    stream.insert(stream.end(), 3, 0x00);
    stream.insert(stream.end(), 3, 0xF5);
    stream.insert(stream.end(), {0xFE, 1, 0, static_cast<std::uint8_t>(s), 1, 0xF7});
    stream.insert(stream.end(), 22, 0x4E);
    stream.insert(stream.end(), 3, 0x00);
    stream.insert(stream.end(), 3, 0xF5);
    stream.push_back(0xFB);
    stream.insert(stream.end(), kSecSize, 0xE5);
    stream.push_back(0xF7);
  }
  while (stream.size() < 6250) {
    stream.push_back(0x4E);
  }
  rig.fdc.write_track(1);
  rig.fdc.write_command(0xF0);  // Write Track
  std::size_t p = 0;
  for (int i = 0; i < 8'000'000; ++i) {
    const auto st = rig.fdc.read_status();
    if ((st & kBusy) == 0) {
      break;
    }
    if (rig.fdc.data_request() && p < stream.size()) {
      rig.fdc.write_data(stream[p++]);
    } else {
      rig.fdc.clock(16);
    }
  }
  CHECK(p >= 6250);
  const auto got = rig.read_sector(0, 1, 10);
  REQUIRE(got.size() == static_cast<std::size_t>(kSecSize));
  for (const auto b : got) {
    REQUIRE(b == 0xE5);
  }
}

// TR-DOS on the Scorpion can issue a Write Track (&FC) where it means something else. On the chip, a
// Write Track whose first byte isn't in the data register by the index pulse ends there with Lost
// Data, writing nothing, so the host's wait for INTRQ ends.
TEST_CASE("WD1793: Write Track with no data ends at the index pulse with Lost Data", "[floppy][wd1793]") {
  constexpr std::uint8_t kLostData = 0x04;
  const auto raw = make_raw();
  Rig rig(raw);
  rig.seek(0, 1);
  rig.fdc.write_track(1);
  rig.fdc.write_command(0xFC);
  int cycles = 0;
  for (int i = 0; i < 4'000'000 && rig.fdc.active(); i += 16) {
    rig.fdc.clock(16);
    cycles += 16;
  }
  CHECK(rig.fdc.int_request());  // before the status read, which clears it
  const auto st = rig.fdc.read_status();
  CHECK((st & kBusy) == 0);
  CHECK((st & kLostData) != 0);
  INFO("cycles " << cycles);
  CHECK(cycles > 3'546'900 / 10);       // not at once
  CHECK(cycles <= 3'546'900 / 5 + 64);  // within a revolution
  const auto got = rig.read_sector(0, 1, 3);
  const auto off = raw_offset(1, 0, 3);
  REQUIRE(got.size() == static_cast<std::size_t>(kSecSize));
  for (int i = 0; i < kSecSize; ++i) {
    REQUIRE(got[static_cast<std::size_t>(i)] == raw[off + static_cast<std::size_t>(i)]);  // the track untouched
  }
}

namespace {

constexpr std::uint8_t kLostData = 0x04;

// With paced_reads, the CPU cycle (from the command) at which each byte's DRQ rose.
std::vector<int> paced_drq_cycles(Wd1793& fdc) {
  std::vector<int> at;
  int cycle = 0;
  for (int i = 0; i < 4'000'000 && (fdc.read_status() & kBusy) != 0; ++i) {
    if (fdc.data_request()) {
      at.push_back(cycle);
      static_cast<void>(fdc.read_data());
    }
    fdc.clock(4);
    cycle += 4;
  }
  return at;
}

} // namespace

TEST_CASE("WD1793: paced reads bring a sector's bytes a byte time apart", "[floppy][wd1793]") {
  const auto raw = make_raw();
  Rig rig(raw);
  rig.fdc.paced_reads = true;
  const auto got = rig.read_sector(0, 1, 7);
  REQUIRE(got.size() == static_cast<std::size_t>(kSecSize));
  const auto off = raw_offset(1, 0, 7);
  for (int i = 0; i < kSecSize; ++i) {
    REQUIRE(got[static_cast<std::size_t>(i)] == raw[off + static_cast<std::size_t>(i)]);
  }
  CHECK((rig.fdc.read_status() & kLostData) == 0);

  rig.fdc.write_sector(3);
  rig.fdc.write_command(0x80);
  const auto at = paced_drq_cycles(rig.fdc);
  REQUIRE(at.size() == static_cast<std::size_t>(kSecSize));
  // 32 us a byte in double density, at the Beta's 3.5469 MHz: 113.5 cycles
  const double per_byte = static_cast<double>(at.back() - at.front()) / (kSecSize - 1);
  CHECK(per_byte > 112.0);
  CHECK(per_byte < 115.0);
}

TEST_CASE("WD1793: Read Track gives the track's own bytes, CRCs and all", "[floppy][wd1793]") {
  for (const bool paced : {false, true}) {
    CAPTURE(paced);
    Rig rig(make_raw());
    rig.fdc.paced_reads = paced;
    std::vector<std::uint8_t> got;
    rig.fdc.write_command(0xE4);
    for (int i = 0; i < 4'000'000 && (rig.fdc.read_status() & kBusy) != 0; ++i) {
      if (rig.fdc.data_request()) {
        got.push_back(rig.fdc.read_data());
      }
      rig.fdc.clock(4);
    }
    CHECK(got.size() > 6000);
    // (the first of the three A1s, after zeros, has a C2's cells across it and reads as one)
    const auto crc = mfm_format::id_field_crc(0, 0, 5, 1);
    const std::vector<std::uint8_t> id = {
        0xA1, 0xA1, 0xFE, 0, 0, 5, 1, static_cast<std::uint8_t>(crc >> 8), static_cast<std::uint8_t>(crc), 0x4E};
    CHECK(std::search(got.begin(), got.end(), id.begin(), id.end()) != got.end());
  }
}

TEST_CASE("WD1793: a paced Read Track nobody reads ends at the next index pulse", "[floppy][wd1793]") {
  Rig rig(make_raw());
  rig.fdc.paced_reads = true;
  rig.fdc.write_command(0xE4);
  int cycles = 0;
  while ((rig.fdc.read_status() & kBusy) != 0 && cycles < 4'000'000) {
    rig.fdc.clock(4);
    cycles += 4;
  }
  // two turns at the most, after the head has settled
  CHECK(cycles < 3'546'900 / 5 * 2 + 3'546'900 / 20);
  CHECK((rig.fdc.read_status() & kLostData) != 0);
}

TEST_CASE("WD1793: a paced Read Address gives the next ID to pass the head", "[floppy][wd1793]") {
  const auto raw = make_raw();
  Rig rig(raw);
  rig.fdc.paced_reads = true;
  rig.fdc.paced_addresses = true;
  rig.fdc.clock(3'546'900); // the drive comes up to speed: the disk doesn't turn before that
  rig.seek(0, 0);
  int last = 0;
  for (int turn = 0; turn < 3; ++turn) {
    rig.fdc.write_command(0xC0);
    CHECK_FALSE(rig.fdc.data_request()); // nothing has passed yet
    std::vector<std::uint8_t> id;
    for (int i = 0; i < 4'000'000 && (rig.fdc.read_status() & kBusy) != 0; ++i) {
      if (rig.fdc.data_request()) {
        id.push_back(rig.fdc.read_data());
      }
      rig.fdc.clock(4);
    }
    REQUIRE(id.size() == 6);
    CHECK(id[0] == 0);
    CHECK((rig.fdc.read_status() & (kLostData | 0x08)) == 0);
    CHECK((turn == 0 || id[2] != last)); // the disk has turned since
    last = id[2];
  }
}

TEST_CASE("WD1793: a paced read nobody keeps up with ends in Lost Data", "[floppy][wd1793]") {
  const auto raw = make_raw();
  Rig rig(raw);
  rig.fdc.paced_reads = true;
  rig.seek(0, 0);
  rig.fdc.write_track(0);
  rig.fdc.write_sector(2);
  rig.fdc.write_command(0x80);
  rig.run_until_idle(); // never reads the data register
  CHECK((rig.fdc.read_status() & kLostData) != 0);
  // the last byte still asks to be read, and reading it ends that: a DMA chip on the line would go on for ever
  // otherwise
  CHECK(rig.fdc.data_request());
  static_cast<void>(rig.fdc.read_data());
  CHECK_FALSE(rig.fdc.data_request());
}

TEST_CASE("WD1793: a paced read takes as long as the flux track's timing says", "[floppy][wd1793]") {
  // A standard track whose second half was written 3% slow, as a copy protection's long sector is.
  std::vector<TrackSector> sectors;
  for (int r = 1; r <= kSectors; ++r) {
    TrackSector s;
    s.r = static_cast<std::uint8_t>(r);
    s.n = 1;
    s.data.assign(kSecSize, static_cast<std::uint8_t>(r));
    sectors.push_back(std::move(s));
  }
  const auto standard = mfm_format::build_standard_track(sectors);
  const int count = standard->cell_count();
  const int half = count / 2;
  std::vector<std::uint32_t> timing;
  const auto time_at = [&](std::int64_t cell) {
    return static_cast<std::uint32_t>(cell <= half ? cell * 2000 : half * 2000 + (cell - half) * 2060);
  };
  for (int at = 0; at < count; at += MfmTrack::kTimingStride) {
    timing.push_back(time_at(at));
  }
  timing.push_back(time_at(count));
  auto disk = std::make_shared<FluxDisk>();
  disk->set_track(0, 0,
                  std::make_shared<const MfmTrack>(standard->packed_cells(), count, std::vector<std::uint8_t>{},
                                                   std::move(timing)));
  FloppyDrive drive{FloppyDriveProfile{kCyls, kHeads, 300}};
  drive.disk = disk;
  drive.motor_on = true;
  Wd1793 fdc;
  fdc.drives[0] = &drive;
  fdc.configure_timing(3'546'900);
  fdc.reset();
  fdc.paced_reads = true;
  fdc.set_system(0, 0, true);
  const auto transfer = [&](int r) {
    fdc.write_track(0);
    fdc.write_sector(static_cast<std::uint8_t>(r));
    fdc.write_command(0x80);
    const auto at = paced_drq_cycles(fdc);
    REQUIRE(at.size() == static_cast<std::size_t>(kSecSize));
    return at.back() - at.front();
  };
  const int fast = transfer(2);   // in the first half
  const int slow = transfer(15);  // in the second
  CHECK(slow > fast * 102 / 100); // 3% longer, give or take the polling
  CHECK(slow < fast * 104 / 100);
}

TEST_CASE("WD1793: a step changes the track register only when told to, and a step out at track 0 makes it 0",
          "[floppy][wd1793]") {
  Rig rig(make_raw());
  const auto step = [&](std::uint8_t command) {
    rig.fdc.write_command(command);
    for (int i = 0; i < 1'000'000 && (rig.fdc.read_status() & kBusy) != 0; ++i) {
      rig.fdc.clock(16);
    }
    return rig.fdc.read_track();
  };
  rig.seek(0, 0);
  CHECK(step(0x50) == 1); // in, with the register
  CHECK(step(0x40) == 1); // in, without
  CHECK(step(0x70) == 0);
  CHECK(step(0x60) == 0); // now at track 0
  rig.fdc.write_track(6);
  CHECK(step(0x60) == 6);
  CHECK(step(0x70) == 0);
}

TEST_CASE("WD1793: a seek takes as long as its steps, or one more where the machine doesn't ask", "[floppy][wd1793]") {
  const auto cycles = [](bool exact) {
    Rig rig(make_raw());
    rig.fdc.exact_steps = exact;
    rig.seek(0, 0);
    rig.fdc.write_track(0);
    rig.fdc.write_data(1);
    rig.fdc.write_command(0x10); // Seek at 6 ms a step
    int count = 0;
    while ((rig.fdc.read_status() & kBusy) != 0 && count < 1'000'000) {
      rig.fdc.clock(16);
      count += 16;
    }
    return count;
  };
  constexpr int kStep = 3'546'900 * 6 / 1000;
  CHECK(cycles(true) >= kStep - 32);
  CHECK(cycles(true) <= kStep + 64);
  CHECK(cycles(false) >= 2 * kStep - 32);
}

TEST_CASE("WD1793: a read finds its sector in a recording that comes from elsewhere", "[floppy][wd1793]") {
  const auto raw = make_raw();
  Rig rig(raw);
  const auto disk = rig.drive.disk;
  rig.fdc.set_system(0, 0, true);
  rig.fdc.write_track(1);
  rig.fdc.write_sector(3); // the head is on track 0, so it isn't found there
  const MfmTrack& track = *disk->track(1, 0);
  CHECK_FALSE(rig.fdc.read_signal(track)); // nothing is being read
  rig.fdc.write_command(0x80);
  rig.fdc.clock(16);
  REQUIRE(rig.fdc.read_signal(track));
  const auto got = rig.read_out();
  const auto off = raw_offset(1, 0, 3);
  REQUIRE(got.size() == static_cast<std::size_t>(kSecSize));
  CHECK(std::equal(got.begin(), got.end(), raw.begin() + static_cast<std::ptrdiff_t>(off)));
}
